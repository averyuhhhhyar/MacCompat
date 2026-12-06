// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

namespace logic_compat::macho::detail
{

class GraphBinder
{
  public:
    [[nodiscard]] static auto bind(const std::filesystem::path& entry,
                                   const std::filesystem::path& allowed_root,
                                   AbsoluteInstallNames absolute_names,
                                   std::span<const HostImage> host_images, u64 source_budget)
        -> std::expected<BoundGraph, ParseError>;
};

} // namespace logic_compat::macho::detail
