// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat::darwin
{

inline constexpr i32 darwin_eio = 5;
inline constexpr i32 darwin_ebadf = 9;
inline constexpr i32 darwin_einval = 22;
void finish_io_call(i32 saved_errno, bool failed) noexcept;

} // namespace logic_compat::darwin
