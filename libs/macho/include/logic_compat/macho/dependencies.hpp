// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

namespace logic_compat::macho
{

struct DependencyEdge
{
    std::string load_path;
    std::optional<std::size_t> image_index; // Empty for a missing weak provider.
    bool weak;
    bool reexport = false;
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

// Discovers regular, weak and re-export dylib edges without mapping or executing images.
// Canonical files must be inside allowed_root. This is not a filesystem sandbox.
// Missing weak providers keep their edge and ordinal but have no image.
// Confined reads require openat2 (Linux 5.6+) and /proc/thread-self/fd.
[[nodiscard]] std::expected<DependencyGraph, ParseError>
discover_dependencies(const std::filesystem::path& entry,
                      const std::filesystem::path& allowed_root);

} // namespace logic_compat::macho
