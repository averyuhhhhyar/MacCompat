// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat::darwin
{
// Returns zero or a Linux errno for the public adapter to translate.
[[nodiscard]] auto read_statfs64(const char* path, void* output) noexcept -> i32;
} // namespace logic_compat::darwin
