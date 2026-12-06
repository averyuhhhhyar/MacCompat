// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#if !__has_builtin(__builtin_add_overflow)
#error "Byte ranges require __builtin_add_overflow (GCC or Clang)"
#endif

namespace logic_compat
{

// Writes the low 64 bits and returns true if the mathematical sum does not fit.
[[nodiscard]] constexpr bool add_overflows(u64 left, u64 right, u64& sum) noexcept
{
    return __builtin_add_overflow(left, right, &sum);
}

// Checks [offset, offset + length) against an extent without overflowing.
// An empty range at the exact end fits.
[[nodiscard]] constexpr bool byte_range_fits(u64 extent, u64 offset, u64 length) noexcept
{
    u64 end;
    return !add_overflows(offset, length, end) && end <= extent;
}

} // namespace logic_compat
