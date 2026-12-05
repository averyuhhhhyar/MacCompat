// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

namespace logic_compat::macho
{

struct DependencyEdge
{
    std::string load_path;
    std::size_t image_index;
    bool weak;
};

struct DependencyImage
{
    // For a host-provided image this is its install name, not a file.
    std::filesystem::path path;
    std::vector<DependencyEdge> dependencies;
    bool host_provided = false;
};

struct DependencyGraph
{
    // The entry is first. Edges are in dependency load-command order.
    std::vector<DependencyImage> images;
};

enum class AbsoluteInstallNames
{
    host_paths,
    under_allowed_root,
    // Dependencies stay under the root; the explicitly named entry may live elsewhere.
    under_provider_root
};

// Discovers regular and weak dylib edges without mapping or executing images.
// Canonical files must be inside allowed_root. This is not a filesystem sandbox.
// An absent weak dependency is also reported as an incomplete graph.
[[nodiscard]] std::expected<DependencyGraph, ParseError>
discover_dependencies(const std::filesystem::path& entry,
                      const std::filesystem::path& allowed_root);

} // namespace logic_compat::macho
