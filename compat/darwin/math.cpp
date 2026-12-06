// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/math.hpp>

#include <bit>
#include <cerrno>
#include <cmath>

namespace logic_compat::darwin
{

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

} // namespace logic_compat::darwin
