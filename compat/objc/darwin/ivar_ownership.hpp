// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "runtime_internal.hpp"

namespace logic_compat::objc::darwin::detail
{
// Layout spans are empty for a null pointer, otherwise include the validated terminator.
[[nodiscard]] auto
stage_ivar_ownership(std::uint32_t flags, std::uint32_t instance_start, std::uint32_t instance_size,
                     std::span<const std::uint8_t> strong, std::span<const std::uint8_t> weak,
                     std::span<const MethodRecord> methods, std::span<IvarRecord> ivars)
    -> std::expected<void, std::string_view>;
} // namespace logic_compat::objc::darwin::detail
