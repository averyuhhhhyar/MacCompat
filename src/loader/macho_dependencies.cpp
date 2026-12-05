// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/dependencies.hpp>

#include "macho_dependencies_internal.hpp"
#include "macho_file_internal.hpp"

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

constexpr std::size_t max_images = 64;
constexpr std::size_t max_depth = 32;
constexpr std::size_t max_edges = 1024;
constexpr std::size_t max_run_paths = 64;
constexpr std::size_t max_candidates = 8192;
constexpr std::size_t max_path_bytes = 4095;
constexpr std::uint64_t max_file_bytes = 64 * 1024 * 1024;
constexpr std::uint64_t max_source_bytes = 128 * 1024 * 1024;
constexpr std::string_view loader_prefix = "@loader_path/";
constexpr std::string_view executable_prefix = "@executable_path/";
constexpr std::string_view run_path_prefix = "@rpath/";

struct RunPathFrame
{
    const fs::path& image;
    const std::vector<std::string>& run_paths;
    const RunPathFrame* parent;
};

struct ImagePaths
{
    std::vector<std::string> run_paths;
    std::vector<DynamicLibrary> libraries;
    bool executable;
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

std::expected<ImagePaths, ParseError> read_image_paths(const fs::path& path, bool dependency,
                                                       detail::DependencySources* sources,
                                                       std::uint64_t& remaining_bytes)
{
    auto bytes = detail::read_macho_file(
        path, {.maximum_file_bytes =
                   sources ? std::min(max_file_bytes, remaining_bytes) : max_file_bytes});
    if (!bytes)
    {
        return std::unexpected(ParseError{bytes.error().code, bytes.error().offset,
                                          path.string() + ": " + bytes.error().message});
    }
    auto image = inspect_bytes(*bytes);
    if (!image)
    {
        return std::unexpected(ParseError{image.error().code, image.error().offset,
                                          path.string() + ": " + image.error().message});
    }
    if (image->file_type != "dynamic library" &&
        (dependency || (image->file_type != "executable" && image->file_type != "bundle")))
    {
        return error(ErrorCode::unsupported_dependency, path, "unexpected dependency image type");
    }
    if (image->run_paths.size() > max_run_paths || image->dynamic_libraries.size() > max_edges + 1)
    {
        return error(ErrorCode::dependency_limit, path, "too many run paths or dylib commands");
    }
    if (!std::ranges::all_of(image->run_paths, valid_path) ||
        !std::ranges::all_of(image->dynamic_libraries, valid_path, &DynamicLibrary::path))
    {
        return error(ErrorCode::unsupported_dependency, path, "invalid run path or dylib name");
    }
    if (!sources)
    {
        return ImagePaths{std::move(image->run_paths), std::move(image->dynamic_libraries),
                          image->file_type == "executable"};
    }
    ImagePaths paths{image->run_paths, image->dynamic_libraries, image->file_type == "executable"};
    remaining_bytes -= bytes->size();
    sources->images.push_back({std::move(*bytes), std::move(*image)});
    return paths;
}

class Discovery
{
  public:
    Discovery(fs::path root, detail::DependencySources* sources,
              AbsoluteInstallNames absolute_names, std::span<const std::string_view> host_names)
        : root_(std::move(root)), sources_(sources), absolute_names_(absolute_names),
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
        auto index = visit(**canonical, nullptr, 0);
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
            *expanded = root_ / expanded->relative_path();
        }
        return expanded;
    }

    std::expected<std::optional<fs::path>, ParseError> candidate(const fs::path& path,
                                                                 bool require_root = true)
    {
        if (++candidates_ > max_candidates || path.native().size() > max_path_bytes)
        {
            return error(ErrorCode::dependency_limit, path, "dependency search limit exceeded");
        }
        std::error_code status;
        auto resolved = fs::canonical(path, status);
        if (status == std::errc::no_such_file_or_directory || status == std::errc::not_a_directory)
        {
            return std::nullopt;
        }
        if (status)
        {
            return error(ErrorCode::io, path, status.message());
        }
        const auto relative = resolved.lexically_relative(root_);
        if (require_root && (relative.empty() || *relative.begin() == ".."))
        {
            return error(ErrorCode::unsupported_dependency, resolved,
                         "path is outside the dependency root");
        }
        if (!fs::is_regular_file(resolved, status))
        {
            return error(ErrorCode::io, resolved,
                         status ? status.message() : "dependency is not a regular file");
        }
        return resolved;
    }

    std::expected<fs::path, ParseError> resolve(std::string_view load_path,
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

    std::expected<std::size_t, ParseError> visit(const fs::path& path, const RunPathFrame* parent,
                                                 std::size_t depth)
    {
        const auto existing =
            std::ranges::find_if(graph_.images,
                                 [&](const DependencyImage& image)
                                 {
                                     return !image.host_provided && image.path == path;
                                 });
        if (existing != graph_.images.end())
        {
            const auto index = static_cast<std::size_t>(existing - graph_.images.begin());
            if (active_[index])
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
        auto image = read_image_paths(path, parent != nullptr, sources_, remaining_bytes_);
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
        const RunPathFrame frame{path, image->run_paths, parent};
        for (const auto& library : image->libraries)
        {
            if (library.kind == "id")
            {
                continue;
            }
            if (++edges_ > max_edges)
            {
                return error(ErrorCode::dependency_limit, path, "too many dependency edges");
            }
            if (library.kind != "load" && library.kind != "weak load")
            {
                return error(ErrorCode::unsupported_dependency, path,
                             "unsupported dependency load kind for " + library.path);
            }
            const bool weak = library.kind == "weak load";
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
            auto target =
                dependency ? visit(*dependency, &frame, depth + 1) : visit_host(library.path);
            if (!target)
            {
                return std::unexpected(std::move(target.error()));
            }
            graph_.images[index].dependencies.push_back({library.path, *target, weak});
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

    fs::path root_;
    fs::path executable_directory_;
    detail::DependencySources* sources_;
    AbsoluteInstallNames absolute_names_;
    std::span<const std::string_view> host_names_;
    DependencyGraph graph_;
    std::array<bool, max_images> active_{};
    std::size_t edges_ = 0;
    std::size_t candidates_ = 0;
    std::uint64_t remaining_bytes_ = max_source_bytes;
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
    if (status || !fs::is_directory(root, status))
    {
        return error(ErrorCode::io, allowed_root,
                     status ? status.message() : "dependency root is not a directory");
    }
    return Discovery(std::move(root), sources, absolute_names, host_names).discover(entry);
}

} // namespace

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
