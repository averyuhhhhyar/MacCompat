// SPDX-License-Identifier: GPL-3.0-or-later
#include "bundle.hpp"

#include <algorithm>
#include <fstream>
#include <set>
#include <string_view>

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

std::expected<std::string, std::string> parse_plist(std::string_view input,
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
    std::string principal = "NSApplication";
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
            if (base == "NSMainNibFile" || base == "NSMainStoryboardFile")
            {
                return std::unexpected("unsupported Info.plist startup resource: " +
                                       std::string(*key));
            }
            if (base != *key && (base == "NSPrincipalClass" || base == "CFBundleExecutable"))
            {
                return std::unexpected("unsupported qualified Info.plist key: " +
                                       std::string(*key));
            }
            skip_space(input);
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
                principal = *value;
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
    return principal;
}
} // namespace

std::expected<std::optional<std::string>, std::string>
bundle_principal_class(const std::filesystem::path& canonical_executable)
{
    const auto macos = canonical_executable.parent_path();
    const auto contents = macos.parent_path();
    if (!canonical_executable.has_filename() || macos.filename() != "MacOS" ||
        contents.filename() != "Contents" || contents.parent_path().extension() != ".app")
    {
        return std::nullopt;
    }

    const auto path = contents / "Info.plist";
    std::error_code error;
    const auto size = std::filesystem::file_size(path, error);
    if (error)
    {
        return std::unexpected("cannot size Info.plist: " + error.message());
    }
    if (size > max_plist_bytes)
    {
        return std::unexpected("Info.plist exceeds 256 KiB");
    }
    std::ifstream file(path, std::ios::binary);
    std::string bytes(size + 1, '\0');
    file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (file.bad() || !file.eof() || file.gcount() != static_cast<std::streamsize>(size))
    {
        return std::unexpected("cannot read Info.plist or size changed during read");
    }
    bytes.resize(size);
    return parse_plist(bytes, canonical_executable.filename().string());
}
} // namespace logic_compat
