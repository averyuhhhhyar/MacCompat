// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/byte_range.hpp>
#include <logic_compat/types.hpp>

#include <limits>
#include <type_traits>

#include <gtest/gtest.h>

namespace
{

using logic_compat::byte_range_fits;

static_assert(std::is_same_v<i32, std::int32_t> && std::is_same_v<u64, std::uint64_t>);
static_assert(std::is_same_v<usize, std::size_t> && std::is_same_v<isize, std::ptrdiff_t>);
static_assert(std::is_same_v<iptr, std::intptr_t> && std::is_same_v<uptr, std::uintptr_t>);
static_assert(byte_range_fits(4, 1, 3));

TEST(ByteRange, FitsAtTheEndButDoesNotCrossIt)
{
    EXPECT_TRUE(byte_range_fits(0, 0, 0));
    EXPECT_TRUE(byte_range_fits(12, 4, 8));
    EXPECT_TRUE(byte_range_fits(12, 12, 0));
    EXPECT_FALSE(byte_range_fits(12, 4, 9));
    EXPECT_FALSE(byte_range_fits(12, 13, 0));
}

TEST(ByteRange, RejectsRangesThatWouldWrap)
{
    constexpr u64 max = std::numeric_limits<u64>::max();
    EXPECT_TRUE(byte_range_fits(max, 0, max));
    EXPECT_TRUE(byte_range_fits(max, max, 0));
    EXPECT_FALSE(byte_range_fits(max, max, 1));
    EXPECT_FALSE(byte_range_fits(max - 1, max, 1));
}

} // namespace
