// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

namespace logic_compat
{

using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using usize = std::size_t;
using isize = std::ptrdiff_t;
using iptr = std::intptr_t;
using uptr = std::uintptr_t;

using f32 = float;
using f64 = double;
using fext = long double;

#if defined(__SIZEOF_INT128__)
__extension__ using i128 = __int128;
__extension__ using u128 = unsigned __int128;
#endif

#if defined(__SIZEOF_FLOAT128__)
using f128 = __float128;
#endif

static_assert(sizeof(f32) == 4 && sizeof(f64) == 8);

} // namespace logic_compat
