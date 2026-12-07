// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

namespace logic_compat::macho::detail
{

inline constexpr u64 max_legacy_reread_bytes = 512 * 1024 * 1024;

class GraphBinder
{
  public:
    [[nodiscard]] static auto
    bind(const std::filesystem::path& entry, const std::filesystem::path& allowed_root,
         AbsoluteInstallNames absolute_names, std::span<const HostImage> host_images,
         u64 source_budget, u64 reread_budget = max_legacy_reread_bytes,
         MissingLazyHandler on_missing_call = nullptr) -> std::expected<BoundGraph, ParseError>;
};

} // namespace logic_compat::macho::detail
