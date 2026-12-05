// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/dependencies.hpp>

#include <span>
#include <string_view>

namespace logic_compat::macho::detail
{

struct ImageSource
{
    std::vector<std::byte> bytes;
    Inspection inspection;
};

struct DependencySources
{
    std::vector<ImageSource> images;
    std::vector<std::size_t> staging_order;
};

// A host-provided image has an empty source at its graph index.
std::expected<DependencyGraph, ParseError>
discover_dependency_sources(const std::filesystem::path& entry,
                            const std::filesystem::path& allowed_root, DependencySources& sources,
                            AbsoluteInstallNames absolute_names,
                            std::span<const std::string_view> host_install_names = {});

} // namespace logic_compat::macho::detail
