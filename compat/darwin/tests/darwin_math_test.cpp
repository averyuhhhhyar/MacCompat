// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/math.hpp>

#include <bit>
#include <cerrno>
#include <cfenv>
#include <cmath>
#include <concepts>
#include <stdfloat>

#include <gtest/gtest.h>

namespace
{

using namespace logic_compat::darwin;

static_assert(std::same_as<decltype(&HostMath<f32(f32), ::cosf>::call), f32 (*)(f32) noexcept>);
static_assert(std::same_as<decltype(&HostMath<fext(fext, fext), ::fmodl>::call),
                           fext (*)(fext, fext) noexcept>);

f64 failing_host_function(f64 first, f64 second)
{
    errno = ERANGE;
    std::feraiseexcept(FE_OVERFLOW);
    return first - second;
}

TEST(DarwinMath, HostMathRestoresErrnoAndKeepsRaisedExceptions)
{
    using Adapter = HostMath<f64(f64, f64), failing_host_function>;
    for (const int previous : {0, EDOM})
    {
        SCOPED_TRACE(previous);
        errno = previous;
        ASSERT_EQ(std::feclearexcept(FE_ALL_EXCEPT), 0);
        EXPECT_EQ(Adapter::call(50.0, 8.0), 42.0);
        EXPECT_EQ(errno, previous);
        EXPECT_NE(std::fetestexcept(FE_OVERFLOW), 0);
    }
    ASSERT_EQ(std::feclearexcept(FE_ALL_EXCEPT), 0);
}

struct HalfCase
{
    u32 single;
    u32 half;
};

constexpr HalfCase half_cases[] = {
    {0x00000000, 0x0000},
    {0x80000000, 0x8000},
    {0x3f800000, 0x3c00},
    {0xc0000000, 0xc000},
    {0x40490fdb, 0x4248},
    {0x7f800000, 0x7c00},
    {0xff800000, 0xfc00},
    // Ties go to the even neighbour; anything past the tie rounds away.
    {0x3f801000, 0x3c00},
    {0x3f803000, 0x3c02},
    {0x3f801001, 0x3c01},
    {0x3f800fff, 0x3c00},
    {0xbf802fff, 0xbc01},
    // 65504 is the largest finite binary16; the tie at 65520 becomes infinity.
    {0x477fe000, 0x7bff},
    {0x477fefff, 0x7bff},
    {0x477ff000, 0x7c00},
    {0xc77ff000, 0xfc00},
    {0x47800000, 0x7c00},
    {0x7f7fffff, 0x7c00},
    // Subnormal results, including the carry into the smallest normal.
    {0x38800000, 0x0400},
    {0x38000000, 0x0200},
    {0x387fc000, 0x03ff},
    {0x387fe000, 0x0400},
    {0x33800000, 0x0001},
    {0x33c00000, 0x0002},
    {0x34200000, 0x0002},
    {0x33000000, 0x0000},
    {0x33000001, 0x0001},
    {0xb3000001, 0x8001},
    {0x32ffffff, 0x0000},
    {0x00800000, 0x0000},
    {0x00000001, 0x0000},
    {0x807fffff, 0x8000},
    // Quiet and signaling NaNs keep the sign and the top nine payload bits.
    {0x7fc00000, 0x7e00},
    {0x7f800001, 0x7e00},
    {0xffc12000, 0xfe09},
    {0x7fa00000, 0x7f00},
    {0xff801fff, 0xfe00},
    {0x7fffffff, 0x7fff}};

TEST(DarwinMath, HalfConversionRoundsToNearestEven)
{
    for (const auto& [single, half] : half_cases)
    {
        EXPECT_EQ(truncate_to_half(std::bit_cast<f32>(single)), half) << std::hex << single;
    }
}

TEST(DarwinMath, HalfConversionIgnoresTheRoundingModeAndRaisesNothing)
{
    const int previous = std::fegetround();
    for (const int mode : {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO, FE_TONEAREST})
    {
        SCOPED_TRACE(mode);
        ASSERT_EQ(std::fesetround(mode), 0);
        ASSERT_EQ(std::feclearexcept(FE_ALL_EXCEPT), 0);
        for (const auto& [single, half] : half_cases)
        {
            EXPECT_EQ(truncate_to_half(std::bit_cast<f32>(single)), half) << std::hex << single;
        }
        EXPECT_EQ(std::fetestexcept(FE_ALL_EXCEPT), 0);
        EXPECT_EQ(std::fegetround(), mode);
    }
    ASSERT_EQ(std::fesetround(previous), 0);
}

// In the default rounding mode libgcc's soft-float conversion must agree; it
// differs only in honouring other modes and raising exceptions.
TEST(DarwinMath, HalfConversionMatchesTheCompilerAcrossTheSingleRange)
{
    ASSERT_EQ(std::fegetround(), FE_TONEAREST);
    constexpr u32 stride = 4093;
    u32 mismatches = 0;
    for (u64 bits = 0; bits <= 0xffffffff; bits += stride)
    {
        const auto value = std::bit_cast<f32>(static_cast<u32>(bits));
        const u32 expected = std::bit_cast<u16>(static_cast<std::float16_t>(value));
        if (truncate_to_half(value) != expected && mismatches++ < 8)
        {
            ADD_FAILURE() << std::hex << bits << " should convert to " << expected;
        }
    }
    EXPECT_EQ(mismatches, 0U);
    ASSERT_EQ(std::feclearexcept(FE_ALL_EXCEPT), 0);
}

constexpr auto wide(u64 high, u64 low) -> i128
{
    return static_cast<i128>((static_cast<u128>(high) << 64) | low);
}

void expect_division(i128 dividend, i128 divisor, i128 quotient, i128 remainder)
{
    EXPECT_TRUE(divide_i128(dividend, divisor) == quotient);
    EXPECT_TRUE(remainder_i128(dividend, divisor) == remainder);
}

TEST(DarwinMath, SignedWideDivisionTruncatesAndKeepsTheDividendSign)
{
    constexpr auto dividend = wide(0x0123456789abcdef, 0xfedcba9876543210);
    constexpr auto divisor = wide(1, 0x23456789);
    constexpr auto quotient = wide(0, 0x012345678983ac7b);
    constexpr auto remainder = wide(0, 0x555adcc99650673d);
    expect_division(dividend, divisor, quotient, remainder);
    expect_division(-dividend, divisor, -quotient, -remainder);
    expect_division(dividend, -divisor, -quotient, remainder);
    expect_division(-dividend, -divisor, quotient, -remainder);
    expect_division(dividend, wide(0, 0xfedcba987), wide(0x0000000000124924, 0x924998d0f98faf4b),
                    wide(0, 0x00000007915d3e83));
    expect_division(-7, 2, -3, -1);
    expect_division(7, -2, -3, 1);
    expect_division(5, dividend, 0, 5);
    constexpr auto minimum = wide(0x8000000000000000, 0);
    expect_division(minimum, 3, wide(0xd555555555555555, 0x5555555555555556), -2);
    expect_division(minimum, minimum, 1, 0);
    expect_division(minimum + 1, -1, ~minimum, 0);
}

// The quotient 2^127 is unrepresentable; compiler-rt's magnitude division wraps it.
TEST(DarwinMath, SignedWideMinimumDividedByMinusOneWraps)
{
    constexpr auto minimum = wide(0x8000000000000000, 0);
    expect_division(minimum, -1, minimum, 0);
}

TEST(DarwinMath, UnsignedWideDivisionUsesAllBits)
{
    constexpr auto maximum = ~u128{0};
    constexpr auto dividend = static_cast<u128>(wide(0xfedcba9876543210, 0x0123456789abcdef));
    constexpr auto divisor = static_cast<u128>(wide(0x8000000000000000, 1));
    EXPECT_TRUE(divide_u128(maximum, 10) ==
                static_cast<u128>(wide(0x1999999999999999, 0x9999999999999999)));
    EXPECT_TRUE(remainder_u128(maximum, 10) == 5);
    EXPECT_TRUE(divide_u128(maximum, static_cast<u128>(wide(1, 1))) == 0xffffffffffffffff);
    EXPECT_TRUE(remainder_u128(maximum, static_cast<u128>(wide(1, 1))) == 0);
    EXPECT_TRUE(divide_u128(dividend, divisor) == 1);
    EXPECT_TRUE(remainder_u128(dividend, divisor) ==
                static_cast<u128>(wide(0x7edcba9876543210, 0x0123456789abcdee)));
    EXPECT_TRUE(divide_u128(5, maximum) == 0);
    EXPECT_TRUE(remainder_u128(5, maximum) == 5);
}

} // namespace
