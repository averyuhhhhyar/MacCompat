// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat::darwin
{

[[nodiscard]] auto allocate(usize size) noexcept -> void*;
[[nodiscard]] auto allocate_zeroed(usize count, usize size) noexcept -> void*;
[[nodiscard]] auto resize_allocation(void* block, usize size) noexcept -> void*;

} // namespace logic_compat::darwin
