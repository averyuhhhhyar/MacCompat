// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/dependencies.hpp>

#include "macho_dependencies_internal.hpp"
#include "macho_dyld_info_internal.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <system_error>
#include <utility>

namespace logic_compat::macho
{
namespace
{

namespace fs = std::filesystem;

constexpr std::size_t max_images = 256;
constexpr std::size_t max_depth = 32;
constexpr std::size_t max_graph_edges = 2048;
constexpr std::size_t max_image_dependencies = 1024;
constexpr std::size_t max_run_paths = 64;
constexpr std::size_t max_candidates = 8192;
constexpr std::size_t max_path_bytes = 4095;
constexpr std::string_view loader_prefix = "@loader_path/";
constexpr std::string_view executable_prefix = "@executable_path/";
constexpr std::string_view run_path_prefix = "@rpath/";

struct RunPathFrame
{
    const fs::path& image;
    const std::vector<std::string>& run_paths;
    const RunPathFrame* parent;
    bool reexported;
    bool dylib;
};

struct ImagePaths
{
    std::vector<std::string> run_paths;
    std::vector<DynamicLibrary> libraries;
    bool executable;
    bool dylib;
};

struct Candidate
{
    fs::path path;
    detail::FileDescriptor file;
};

std::unexpected<ParseError> error(ErrorCode code, const fs::path& path, std::string message)
{
    return std::unexpected(ParseError{code, 0, path.string() + ": " + std::move(message)});
}

bool valid_path(std::string_view path)
{
    return !path.empty() && path.size() <= max_path_bytes &&
           path.find('\0') == std::string_view::npos;
}

bool is_beneath(const fs::path& relative)
{
    return !relative.empty() && *relative.begin() != "..";
}

std::expected<fs::path, ParseError> expand_path(std::string_view path, const fs::path& image,
                                                bool run_path)
{
    if (valid_path(path))
    {
        if (path.front() == '/')
        {
            return fs::path(path);
        }
        if (run_path && path == "@loader_path")
        {
            return image.parent_path();
        }
        if (path.starts_with(loader_prefix))
        {
            const auto tail = path.substr(loader_prefix.size());
            if (!tail.empty() && tail.front() != '/')
            {
                return image.parent_path() / fs::path(tail);
            }
        }
    }
    return error(ErrorCode::unsupported_dependency, image,
                 "unsupported dependency path: " + std::string(path.substr(0, max_path_bytes)));
}

auto read_image_paths(const fs::path& path, detail::FileDescriptor file, bool dependency,
                      detail::DependencySources* sources) -> std::expected<ImagePaths, ParseError>
{
    detail::SourceDigest digest;
    auto source =
        detail::read_image_source(file, {}, detail::max_slice_bytes, sources ? &digest : nullptr);
    if (!source)
    {
        auto reason = std::move(source.error());
        reason.message = path.string() + ": " + reason.message;
        return std::unexpected(std::move(reason));
    }
    auto& image = source->inspection;
    if (image.file_type != "dynamic library" &&
        (dependency || (image.file_type != "executable" && image.file_type != "bundle")))
    {
        return error(ErrorCode::unsupported_dependency, path, "unexpected dependency image type");
    }
    const bool has_install_id =
        std::ranges::find(image.dynamic_libraries, "id", &DynamicLibrary::kind) !=
        image.dynamic_libraries.end();
    if (image.run_paths.size() > max_run_paths ||
        image.dynamic_libraries.size() > max_image_dependencies + (has_install_id ? 1U : 0U))
    {
        return error(ErrorCode::dependency_limit, path, "too many run paths or dylib commands");
    }
    if (!std::ranges::all_of(image.run_paths, valid_path) ||
        !std::ranges::all_of(image.dynamic_libraries, valid_path, &DynamicLibrary::path))
    {
        return error(ErrorCode::unsupported_dependency, path, "invalid run path or dylib name");
    }
    if (sources)
    {
        sources->images.push_back({digest, image.slice_size});
        if (!sources->has_weak_writes)
        {
            sources->has_weak_writes =
                detail::has_classic_weak_writes(source->slice.view(), image) ||
                detail::has_chained_weak_lookups(source->slice.view(), image);
        }
    }
    return ImagePaths{std::move(image.run_paths), std::move(image.dynamic_libraries),
                      image.file_type == "executable", image.file_type == "dynamic library"};
}

class Discovery
{
  public:
    Discovery(detail::SourceAuthorities& authorities, detail::DependencySources* sources,
              AbsoluteInstallNames absolute_names, std::span<const std::string_view> host_names)
        : authorities_(authorities), sources_(sources), absolute_names_(absolute_names),
          host_names_(host_names)
    {
    }

    std::expected<DependencyGraph, ParseError> discover(const fs::path& entry)
    {
        auto canonical =
            candidate(entry, absolute_names_ != AbsoluteInstallNames::under_provider_root);
        if (!canonical)
        {
            return std::unexpected(std::move(canonical.error()));
        }
        if (!*canonical)
        {
            return error(ErrorCode::missing_dependency, entry, "entry image is missing");
        }
        const auto& path = (*canonical)->path;
        if (!is_beneath(path.lexically_relative(authorities_.root_path)))
        {
            // Provider-root policy can authorize an explicit entry outside the provider tree.
            const auto parent = path.parent_path();
            auto directory = detail::open_source_directory(parent);
            if (!directory)
            {
                return error(directory.error().code, parent, std::move(directory.error().message));
            }
            authorities_.external_entry_path = path;
            authorities_.external_entry_directory = std::move(*directory);
        }
        auto index = visit(std::move(**canonical), nullptr, 0);
        if (!index)
        {
            return std::unexpected(std::move(index.error()));
        }
        return std::move(graph_);
    }

  private:
    std::expected<fs::path, ParseError> expand(std::string_view path, const fs::path& image,
                                               bool run_path) const
    {
        if (!executable_directory_.empty())
        {
            if (run_path && path == "@executable_path")
            {
                return executable_directory_;
            }
            if (path.starts_with(executable_prefix))
            {
                const auto suffix = path.substr(executable_prefix.size());
                if (!suffix.empty() && suffix.front() != '/')
                {
                    return executable_directory_ / fs::path(suffix);
                }
            }
        }
        auto expanded = expand_path(path, image, run_path);
        if (expanded && path.starts_with('/') &&
            absolute_names_ != AbsoluteInstallNames::host_paths)
        {
            *expanded = authorities_.root_path / expanded->relative_path();
        }
        return expanded;
    }

    std::expected<std::optional<Candidate>, ParseError> candidate(const fs::path& path,
                                                                  bool require_root = true)
    {
        if (++candidates_ > max_candidates || path.native().size() > max_path_bytes)
        {
            return error(ErrorCode::dependency_limit, path, "dependency search limit exceeded");
        }
        auto file = detail::open_file_metadata(path);
        if (!file)
        {
            const auto status = file.error();
            if (status == std::errc::no_such_file_or_directory ||
                status == std::errc::not_a_directory)
            {
                return std::nullopt;
            }
            return error(ErrorCode::io, path, status.message());
        }
        // Bind the alias resolution to the object it selected, even if the live root
        // pathname now names a different tree than the retained directory descriptor.
        std::error_code status;
        auto resolved = fs::read_symlink(detail::descriptor_path(*file), status);
        if (status || !resolved.is_absolute())
        {
            return error(ErrorCode::io, path,
                         "cannot resolve Mach-O source through /proc/thread-self/fd" +
                             (status ? ": " + status.message() : std::string{}));
        }
        if (require_root && !is_beneath(resolved.lexically_relative(authorities_.root_path)))
        {
            return error(ErrorCode::unsupported_dependency, resolved,
                         "path is outside the dependency root");
        }
        return Candidate{std::move(resolved), std::move(*file)};
    }

    std::expected<Candidate, ParseError> resolve(std::string_view load_path,
                                                 const RunPathFrame& frame)
    {
        if (!valid_path(load_path))
        {
            return error(ErrorCode::unsupported_dependency, frame.image, "invalid dependency path");
        }
        if (load_path.starts_with(run_path_prefix))
        {
            const auto tail = load_path.substr(run_path_prefix.size());
            if (tail.empty() || tail.front() == '/')
            {
                return error(ErrorCode::unsupported_dependency, frame.image,
                             "invalid @rpath suffix");
            }
            for (auto owner = &frame; owner; owner = owner->parent)
            {
                for (const auto& run_path : owner->run_paths)
                {
                    auto directory = expand(run_path, owner->image, true);
                    if (!directory)
                    {
                        return std::unexpected(std::move(directory.error()));
                    }
                    auto resolved = candidate(*directory / fs::path(tail));
                    if (!resolved)
                    {
                        return std::unexpected(std::move(resolved.error()));
                    }
                    if (*resolved)
                    {
                        return std::move(**resolved);
                    }
                }
            }
        }
        else
        {
            auto expanded = expand(load_path, frame.image, false);
            if (!expanded)
            {
                return std::unexpected(std::move(expanded.error()));
            }
            auto resolved = candidate(*expanded);
            if (!resolved)
            {
                return std::unexpected(std::move(resolved.error()));
            }
            if (*resolved)
            {
                return std::move(**resolved);
            }
        }
        return error(ErrorCode::missing_dependency, frame.image,
                     "missing dependency " + std::string(load_path));
    }

    std::expected<std::size_t, ParseError> visit(Candidate candidate, const RunPathFrame* parent,
                                                 std::size_t depth, std::string_view kind = {})
    {
        const auto& path = candidate.path;
        auto file = authorities_.open(path, &candidate.file);
        candidate.file = detail::FileDescriptor{};
        if (!file)
        {
            return error(file.error().code, path, std::move(file.error().message));
        }
        const auto existing =
            std::ranges::find_if(graph_.images,
                                 [&](const DependencyImage& image)
                                 {
                                     return !image.host_provided && image.path == path;
                                 });
        if (existing != graph_.images.end())
        {
            const auto index = static_cast<std::size_t>(existing - graph_.images.begin());
            const bool loads_own_umbrella = kind == "load" && parent && parent->reexported &&
                                            parent->parent && parent->parent->dylib &&
                                            parent->parent->image == path;
            if (active_[index] && !loads_own_umbrella)
            {
                return error(ErrorCode::dependency_cycle, path, "dependency cycle is unsupported");
            }
            return index;
        }
        const auto index = graph_.images.size();
        if (depth >= max_depth || index >= max_images)
        {
            return error(ErrorCode::dependency_limit, path,
                         "dependency graph size or depth exceeds limit");
        }
        auto image = read_image_paths(path, std::move(*file), parent != nullptr, sources_);
        if (!image)
        {
            return std::unexpected(std::move(image.error()));
        }
        graph_.images.push_back({path, {}});
        if (!parent && image->executable)
        {
            executable_directory_ = path.parent_path();
        }
        active_[index] = true;
        const RunPathFrame frame{path, image->run_paths, parent, kind == "re-export", image->dylib};
        for (const auto& library : image->libraries)
        {
            if (library.kind == "id")
            {
                continue;
            }
            if (++edges_ > max_graph_edges)
            {
                return error(ErrorCode::dependency_limit, path, "too many dependency edges");
            }
            const bool weak = library.kind == "weak load";
            const bool reexport = library.kind == "re-export";
            if (library.kind != "load" && !weak && !reexport)
            {
                return error(ErrorCode::unsupported_dependency, path,
                             "unsupported dependency load kind for " + library.path);
            }
            auto dependency = resolve(library.path, frame);
            if (!dependency && dependency.error().code != ErrorCode::missing_dependency)
            {
                return std::unexpected(std::move(dependency.error()));
            }
            if (!dependency && std::ranges::find(host_names_, library.path) == host_names_.end())
            {
                if (!weak)
                {
                    return std::unexpected(std::move(dependency.error()));
                }
                graph_.images[index].dependencies.push_back({library.path, std::nullopt, weak});
                continue;
            }
            auto target = dependency
                              ? visit(std::move(*dependency), &frame, depth + 1, library.kind)
                              : visit_host(library.path);
            if (!target)
            {
                return std::unexpected(std::move(target.error()));
            }
            graph_.images[index].dependencies.push_back({library.path, *target, weak, reexport});
        }
        active_[index] = false;
        if (sources_)
        {
            sources_->staging_order.push_back(index);
        }
        return index;
    }

    std::expected<std::size_t, ParseError> visit_host(const std::string& install_name)
    {
        const auto existing =
            std::ranges::find_if(graph_.images,
                                 [&](const DependencyImage& image)
                                 {
                                     return image.host_provided && image.path == install_name;
                                 });
        if (existing != graph_.images.end())
        {
            return static_cast<std::size_t>(existing - graph_.images.begin());
        }
        const auto index = graph_.images.size();
        if (index >= max_images)
        {
            return error(ErrorCode::dependency_limit, install_name,
                         "dependency graph size exceeds limit");
        }
        graph_.images.push_back({install_name, {}, true});
        if (sources_)
        {
            sources_->images.emplace_back();
            sources_->staging_order.push_back(index);
        }
        return index;
    }

    detail::SourceAuthorities& authorities_;
    fs::path executable_directory_;
    detail::DependencySources* sources_;
    AbsoluteInstallNames absolute_names_;
    std::span<const std::string_view> host_names_;
    DependencyGraph graph_;
    std::array<bool, max_images> active_{};
    std::size_t edges_ = 0;
    std::size_t candidates_ = 0;
};

std::expected<DependencyGraph, ParseError>
discover(const fs::path& entry, const fs::path& allowed_root, detail::DependencySources* sources,
         AbsoluteInstallNames absolute_names, std::span<const std::string_view> host_names)
{
    if (!valid_path(entry.native()) || !valid_path(allowed_root.native()))
    {
        return error(ErrorCode::unsupported_dependency, entry, "invalid entry or dependency root");
    }
    std::error_code status;
    auto root = fs::canonical(allowed_root, status);
    if (status)
    {
        return error(ErrorCode::io, allowed_root, status.message());
    }
    auto directory = detail::open_source_directory(root);
    if (!directory)
    {
        return error(directory.error().code, allowed_root, std::move(directory.error().message));
    }
    detail::SourceAuthorities local;
    auto& authorities = sources ? sources->authorities : local;
    authorities.root_path = std::move(root);
    authorities.root = std::move(*directory);
    return Discovery(authorities, sources, absolute_names, host_names).discover(entry);
}

} // namespace

auto detail::SourceAuthorities::open(const fs::path& canonical_path,
                                     const FileDescriptor* discovered) const
    -> std::expected<FileDescriptor, ParseError>
{
    // Canonical aliases were resolved by discovery. Never follow new aliases when opening.
    const auto relative = canonical_path.lexically_relative(root_path);
    if (is_beneath(relative))
    {
        return open_image_file(root, relative, discovered);
    }
    if (canonical_path == external_entry_path)
    {
        return open_image_file(external_entry_directory, canonical_path.filename(), discovered);
    }
    return std::unexpected(
        ParseError{ErrorCode::unsupported_dependency, 0, "path is outside the dependency root"});
}

std::expected<DependencyGraph, ParseError> discover_dependencies(const fs::path& entry,
                                                                 const fs::path& allowed_root)
{
    return discover(entry, allowed_root, nullptr, AbsoluteInstallNames::host_paths, {});
}

std::expected<DependencyGraph, ParseError>
detail::discover_dependency_sources(const fs::path& entry, const fs::path& allowed_root,
                                    DependencySources& sources, AbsoluteInstallNames absolute_names,
                                    std::span<const std::string_view> host_install_names)
{
    return discover(entry, allowed_root, &sources, absolute_names, host_install_names);
}

} // namespace logic_compat::macho
