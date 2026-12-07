// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/bundle.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <linux/openat2.h>
#include <memory>
#include <set>
#include <string_view>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace logic_compat
{
namespace
{
constexpr std::size_t max_plist_bytes = 256 * 1024;
constexpr std::string_view whitespace = " \t\r\n";

void skip_space(std::string_view& input)
{
    input.remove_prefix(std::min(input.find_first_not_of(whitespace), input.size()));
}

bool take(std::string_view& input, std::string_view token)
{
    if (!input.starts_with(token))
    {
        return false;
    }
    input.remove_prefix(token.size());
    return true;
}

std::optional<std::string_view> text(std::string_view& input, std::string_view opening,
                                     std::string_view closing)
{
    if (!take(input, opening))
    {
        return std::nullopt;
    }
    const auto end = input.find('<');
    const auto value = input.substr(0, end);
    // Literal ASCII text only; reject rather than expanding references or normalizing CR.
    if (end == input.npos || value.find_first_of("&\r") != value.npos || value.contains("]]>") ||
        !std::ranges::all_of(value,
                             [](unsigned char c)
                             {
                                 return (c >= ' ' && c <= '~') || c == '\t' || c == '\n';
                             }))
    {
        return std::nullopt;
    }
    input.remove_prefix(end);
    return take(input, closing) ? std::optional(value) : std::nullopt;
}

// Consumes one well-formed value whose contents the launcher does not use.
bool skip_value(std::string_view& input, unsigned depth = 0)
{
    constexpr unsigned max_depth = 16;
    constexpr std::array<std::string_view, 5> scalars{"string", "integer", "real", "date", "data"};
    if (take(input, "<true/>") || take(input, "<false/>") || take(input, "<array/>") ||
        take(input, "<dict/>") || take(input, "<string/>"))
    {
        return true;
    }
    for (const auto scalar : scalars)
    {
        if (take(input, "<" + std::string(scalar) + ">"))
        {
            // Unused text may hold UTF-8 and entity references; it is not decoded.
            input.remove_prefix(std::min(input.find('<'), input.size()));
            return take(input, "</" + std::string(scalar) + ">");
        }
    }
    const bool dictionary = input.starts_with("<dict>");
    if (depth == max_depth || (!dictionary && !take(input, "<array>")))
    {
        return false;
    }
    take(input, "<dict>");
    const std::string_view closing = dictionary ? "</dict>" : "</array>";
    for (skip_space(input); !take(input, closing); skip_space(input))
    {
        if (dictionary)
        {
            if (!text(input, "<key>", "</key>"))
            {
                return false;
            }
            skip_space(input);
        }
        if (!skip_value(input, depth + 1))
        {
            return false;
        }
    }
    return true;
}

std::expected<BundleInfo, std::string> parse_plist(std::string_view input,
                                                   std::string_view executable)
{
    if (input.starts_with("bplist"))
    {
        return std::unexpected("binary Info.plist is unsupported");
    }
    take(input, "\xEF\xBB\xBF");
    if (!take(input, R"(<?xml version="1.0" encoding="UTF-8"?>)"))
    {
        take(input, R"(<?xml version="1.0"?>)");
    }
    skip_space(input);
    // Accept the conventional declaration as an inert literal; never resolve its URL.
    take(input, R"(<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" )"
                R"("http://www.apple.com/DTDs/PropertyList-1.0.dtd">)");
    skip_space(input);
    if (!take(input, R"(<plist version="1.0">)") && !take(input, "<plist>"))
    {
        return std::unexpected("invalid or unsupported Info.plist prolog");
    }
    skip_space(input);
    std::set<std::string_view> keys;
    BundleInfo info{};
    info.principal_class = "NSApplication";
    if (!take(input, "<dict/>"))
    {
        if (!take(input, "<dict>"))
        {
            return std::unexpected("expected a dictionary in Info.plist");
        }
        skip_space(input);
        while (!take(input, "</dict>"))
        {
            const auto key = text(input, "<key>", "</key>");
            if (!key || key->empty())
            {
                return std::unexpected("expected a literal nonempty Info.plist key");
            }
            if (!keys.insert(*key).second)
            {
                return std::unexpected("duplicate Info.plist key: " + std::string(*key));
            }
            const auto base = key->substr(0, key->find_first_of("-~"));
            if (base != *key && (base == "NSPrincipalClass" || base == "CFBundleExecutable" ||
                                 base == "NSMainNibFile" || base == "NSMainStoryboardFile"))
            {
                return std::unexpected("unsupported qualified Info.plist key: " +
                                       std::string(*key));
            }
            skip_space(input);
            if (*key != "CFBundleExecutable" && *key != "NSPrincipalClass" &&
                *key != "NSMainNibFile" && *key != "NSMainStoryboardFile")
            {
                if (*key == "CFBundleDisplayName" || (*key == "CFBundleName" && !info.display_name))
                {
                    auto name_input = input;
                    const auto name = text(name_input, "<string>", "</string>");
                    if (name && !name->empty())
                    {
                        info.display_name = *name;
                    }
                }
                if (!skip_value(input))
                {
                    return std::unexpected("malformed or unsupported Info.plist value for " +
                                           std::string(*key));
                }
                skip_space(input);
                continue;
            }
            const auto value = take(input, "<string/>") ? std::optional(std::string_view{})
                                                        : text(input, "<string>", "</string>");
            if (!value)
            {
                return std::unexpected("expected a literal Info.plist string for " +
                                       std::string(*key));
            }
            if (*key == "CFBundleExecutable" && *value != executable)
            {
                return std::unexpected("CFBundleExecutable does not match executable filename");
            }
            if (*key == "NSPrincipalClass")
            {
                if (value->empty() || value->find_first_of(whitespace) != value->npos)
                {
                    return std::unexpected("invalid NSPrincipalClass name in Info.plist");
                }
                info.principal_class = *value;
            }
            if (*key == "NSMainNibFile")
            {
                if (value->empty() || value->contains('/') || value->starts_with('.'))
                {
                    return std::unexpected("invalid NSMainNibFile name in Info.plist");
                }
                info.main_nib = *value;
            }
            if (*key == "NSMainStoryboardFile")
            {
                if (value->empty() || value->size() > 180 ||
                    value->find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                             "0123456789_-") != value->npos)
                {
                    return std::unexpected("invalid NSMainStoryboardFile name in Info.plist");
                }
                info.main_storyboard = *value;
            }
            skip_space(input);
        }
    }
    skip_space(input);
    if (!take(input, "</plist>"))
    {
        return std::unexpected("expected end of Info.plist");
    }
    skip_space(input);
    if (!input.empty())
    {
        return std::unexpected("trailing content in Info.plist");
    }
    if (info.main_nib && info.main_storyboard)
    {
        return std::unexpected(
            "ambiguous bundle startup: both NSMainNibFile and NSMainStoryboardFile");
    }
    return info;
}
} // namespace

auto bundle_contents(const std::filesystem::path& canonical_executable)
    -> std::optional<std::filesystem::path>
{
    const auto macos = canonical_executable.parent_path();
    const auto contents = macos.parent_path();
    if (!canonical_executable.has_filename() || macos.filename() != "MacOS" ||
        contents.filename() != "Contents" || contents.parent_path().extension() != ".app")
    {
        return std::nullopt;
    }
    return contents;
}

auto bundle_info(const std::filesystem::path& canonical_executable)
    -> std::expected<std::optional<BundleInfo>, std::string>
{
    const auto contents = bundle_contents(canonical_executable);
    if (!contents)
    {
        return std::nullopt;
    }
    const int root =
        ::open(contents->parent_path().c_str(), O_DIRECTORY | O_PATH | O_CLOEXEC | O_NOFOLLOW);
    if (root < 0)
    {
        return std::unexpected("cannot open application bundle");
    }
    const open_how how{.flags = O_RDONLY | O_NONBLOCK | O_CLOEXEC,
                       .mode = 0,
                       .resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS};
    int fd =
        static_cast<int>(::syscall(SYS_openat2, root, "Contents/Info.plist", &how, sizeof(how)));
    if (fd < 0 && errno == ENOSYS)
    {
        // Without scoped resolution, check the kernel's path for the pinned file before reading.
        // Checking directory components before opening the file would race a directory rename.
        const int pinned = ::openat(root, "Contents/Info.plist", O_PATH | O_CLOEXEC | O_NOFOLLOW);
        if (pinned >= 0)
        {
            const auto descriptor = std::filesystem::path("/proc/self/fd") / std::to_string(pinned);
            std::error_code error;
            struct stat metadata{};
            if (::fstat(pinned, &metadata) == 0 && S_ISREG(metadata.st_mode) &&
                std::filesystem::read_symlink(descriptor, error) == *contents / "Info.plist" &&
                !error)
            {
                fd = ::open(descriptor.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            }
            ::close(pinned);
        }
    }
    ::close(root);
    if (fd < 0)
    {
        return std::unexpected("cannot open Info.plist beneath application bundle");
    }
    auto close = [](std::FILE* file)
    {
        std::fclose(file);
    };
    const std::unique_ptr<std::FILE, decltype(close)> file(::fdopen(fd, "rb"));
    if (!file)
    {
        ::close(fd);
        return std::unexpected("cannot read Info.plist");
    }
    struct stat status{};
    if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_size < 0)
    {
        return std::unexpected("Info.plist is not a regular file");
    }
    const auto size = static_cast<std::uintmax_t>(status.st_size);
    if (size > max_plist_bytes)
    {
        return std::unexpected("Info.plist exceeds 256 KiB");
    }
    std::string bytes(size + 1, '\0');
    if (std::fread(bytes.data(), 1, bytes.size(), file.get()) != size || std::ferror(file.get()))
    {
        return std::unexpected("cannot read Info.plist or size changed during read");
    }
    bytes.resize(size);
    auto info = parse_plist(bytes, canonical_executable.filename().string());
    if (!info)
    {
        return std::unexpected(std::move(info.error()));
    }
    info->bundle_path = contents->parent_path();
    return std::move(*info);
}
} // namespace logic_compat
