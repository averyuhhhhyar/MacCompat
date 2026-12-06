// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat
{

// Checks [offset, offset + length) against an extent without overflowing.
// An empty range at the exact end fits.
[[nodiscard]] constexpr bool byte_range_fits(u64 extent, u64 offset, u64 length) noexcept
{
    return offset <= extent && length <= extent - offset;
}

} // namespace logic_compat
