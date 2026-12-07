// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/math.hpp>

#include <bit>
#include <cerrno>
#include <cmath>

namespace logic_compat::darwin
{

namespace
{

auto magnitude(i128 value) noexcept -> u128
{
    const auto bits = static_cast<u128>(value);
    return value < 0 ? -bits : bits;
}

} // namespace

auto power(f64 base, f64 exponent) noexcept -> f64
{
    // Darwin's Intel pow signals floating-point exceptions without reporting
    // Linux math errno. Keep the hardware flags raised by the host call.
    const int previous_errno = errno;
    const auto result = std::pow(base, exponent);
    errno = previous_errno;
    return result;
}

auto classify_double(f64 value) noexcept -> int
{
    enum
    {
        darwin_nan = 1,
        darwin_infinite = 2,
        darwin_zero = 3,
        darwin_normal = 4,
        darwin_subnormal = 5
    };
    constexpr u64 exponent_mask = 0x7ff0000000000000;
    constexpr u64 fraction_mask = 0x000fffffffffffff;
    // Inspect binary64 without floating-point comparisons, even for signaling NaNs.
    const auto bits = std::bit_cast<u64>(value);
    const auto exponent = bits & exponent_mask;
    const auto fraction = bits & fraction_mask;
    if (exponent == exponent_mask)
    {
        return fraction == 0 ? darwin_infinite : darwin_nan;
    }
    if (exponent == 0)
    {
        return fraction == 0 ? darwin_zero : darwin_subnormal;
    }
    return darwin_normal;
}

auto divide_i128(i128 dividend, i128 divisor) noexcept -> i128
{
    const u128 quotient = magnitude(dividend) / magnitude(divisor);
    return static_cast<i128>((dividend < 0) != (divisor < 0) ? -quotient : quotient);
}

auto remainder_i128(i128 dividend, i128 divisor) noexcept -> i128
{
    const u128 remainder = magnitude(dividend) % magnitude(divisor);
    return static_cast<i128>(dividend < 0 ? -remainder : remainder);
}

auto divide_u128(u128 dividend, u128 divisor) noexcept -> u128
{
    return dividend / divisor;
}

auto remainder_u128(u128 dividend, u128 divisor) noexcept -> u128
{
    return dividend % divisor;
}

auto truncate_to_half(f32 value) noexcept -> u32
{
    constexpr u32 single_infinity = 0x7f800000;
    constexpr u32 two_to_16 = 0x47800000;
    constexpr u32 smallest_normal_half_exponent = 113;
    constexpr u32 half_infinity = 0x7c00;
    constexpr u32 half_quiet_bit = 0x0200;

    const auto bits = std::bit_cast<u32>(value);
    const u32 sign = (bits >> 16) & 0x8000;
    const u32 magnitude = bits & 0x7fffffff;
    if (magnitude > single_infinity)
    {
        const u32 payload = (magnitude >> 13) & 0x01ff;
        return sign | half_infinity | half_quiet_bit | payload;
    }
    if (magnitude >= two_to_16)
    {
        return sign | half_infinity;
    }

    const u32 exponent = magnitude >> 23;
    const bool normal = exponent >= smallest_normal_half_exponent;
    // A subnormal result counts units of 2^-24, the weight of the significand's
    // lowest bit at exponent 126.
    const u32 shift = normal ? 13 : 126 - exponent;
    if (shift > 25)
    {
        return sign;
    }
    const u32 significand = (magnitude & 0x007fffff) | 0x00800000;
    const u32 discarded = significand & ((u32{1} << shift) - 1);
    const u32 tie = u32{1} << (shift - 1);
    // The implicit bit lands in the exponent field, and a carry out of the
    // significand moves to the next exponent, up to infinity.
    u32 half =
        (significand >> shift) + (normal ? (exponent - smallest_normal_half_exponent) << 10 : 0);
    if (discarded > tie || (discarded == tie && (half & 1) != 0))
    {
        ++half;
    }
    return sign | half;
}

} // namespace logic_compat::darwin
