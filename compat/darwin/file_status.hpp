// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

struct statx;

namespace logic_compat::darwin
{
// Returns a host error number. Conversion errors precede any write to the guest.
[[nodiscard]] auto copy_file_status(const struct statx& host, void* output) noexcept -> i32;
} // namespace logic_compat::darwin
