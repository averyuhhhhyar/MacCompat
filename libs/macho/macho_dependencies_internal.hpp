// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/dependencies.hpp>

#include "macho_file_internal.hpp"

#include <span>
#include <string_view>

namespace logic_compat::macho::detail
{

inline constexpr u64 max_slice_bytes = 64 * 1024 * 1024;
inline constexpr u64 max_source_bytes = 128 * 1024 * 1024;

struct SourceAuthorities
{
    std::filesystem::path root_path;
    FileDescriptor root;
    std::filesystem::path external_entry_path;
    FileDescriptor external_entry_directory;

    [[nodiscard]] auto open(const std::filesystem::path& canonical_path,
                            const FileDescriptor* discovered = nullptr) const
        -> std::expected<FileDescriptor, ParseError>;
};

struct DiscoveredSource
{
    SourceDigest digest;
    u64 slice_size;
};

struct DependencySources
{
    SourceAuthorities authorities;
    std::vector<DiscoveredSource> images;
    std::vector<std::size_t> staging_order;
    bool has_weak_writes = false;
};

// A host-provided image has an unused digest at its graph index.
std::expected<DependencyGraph, ParseError>
discover_dependency_sources(const std::filesystem::path& entry,
                            const std::filesystem::path& allowed_root, DependencySources& sources,
                            AbsoluteInstallNames absolute_names,
                            std::span<const std::string_view> host_install_names = {});

} // namespace logic_compat::macho::detail
