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
#if defined(__SIZEOF_INT128__)
static_assert(sizeof(i128) == 16 && sizeof(u128) == 16 && (u128{1} << 64) > UINT64_MAX);
#endif
#if defined(__SIZEOF_FLOAT128__)
static_assert(sizeof(f128) == 16 && f128{1} + 0x1p-112 > f128{1});
#endif
static_assert(byte_range_fits(4, 1, 3));
static_assert(!byte_range_fits(UINT64_MAX, UINT64_MAX, 1));

TEST(ByteRange, CheckedAdditionReportsCarryAndStoresTheLowBits)
{
    u64 end = 1;
    EXPECT_FALSE(logic_compat::add_overflows(UINT64_MAX - 1, end, end));
    EXPECT_EQ(end, UINT64_MAX);
    EXPECT_TRUE(logic_compat::add_overflows(end, 2, end));
    EXPECT_EQ(end, 1U);
}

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
