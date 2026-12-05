// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/dependencies.hpp>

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

std::expected<DependencyGraph, ParseError>
discover_dependency_sources(const std::filesystem::path& entry,
                            const std::filesystem::path& allowed_root, DependencySources& sources,
                            AbsoluteInstallNames absolute_names);

} // namespace logic_compat::macho::detail
