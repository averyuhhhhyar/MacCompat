// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat::darwin
{
// Each call writes an Intel Darwin 64-bit-inode stat record on success.
[[nodiscard]] auto file_status(const char* path, void* output) noexcept -> i32;
[[nodiscard]] auto link_status(const char* path, void* output) noexcept -> i32;
[[nodiscard]] auto descriptor_status(i32 descriptor, void* output) noexcept -> i32;
} // namespace logic_compat::darwin
