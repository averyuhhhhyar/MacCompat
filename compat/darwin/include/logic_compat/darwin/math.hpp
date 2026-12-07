// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <cerrno>
#include <concepts>

namespace logic_compat::darwin
{

// Calls a host libm function that has Darwin's prototype and restores the host
// errno afterwards. Darwin's Intel libm reports math errors only through the
// floating-point exception flags, which stay as the host call raised them.
template <typename Signature, Signature* host_function> struct HostMath;

template <std::floating_point Result, std::floating_point... Arguments,
          Result (*host_function)(Arguments...)>
struct HostMath<Result(Arguments...), host_function>
{
    static auto call(Arguments... arguments) noexcept -> Result
    {
        // GCC knows these functions as builtins: it expands some inline (x87
        // fprem1 for remainder) and models others (cos, sin) as never writing
        // errno, which drops the restoring store. A call through a volatile
        // pointer always reaches the host library and may write errno.
        Result (*volatile opaque_host)(Arguments...) = host_function;
        const int previous_errno = errno;
        const Result result = opaque_host(arguments...);
        errno = previous_errno;
        return result;
    }
};

[[nodiscard]] auto power(f64 base, f64 exponent) noexcept -> f64;
[[nodiscard]] auto classify_double(f64 value) noexcept -> int;

// compiler-rt's 128-bit division entry points: C's truncating division. Like
// compiler-rt, the signed pair divides magnitudes, so the minimum divided by
// -1 wraps to the minimum with remainder 0 where the C operators are undefined.
// A zero divisor stays undefined, as in compiler-rt's source.
[[nodiscard]] auto divide_i128(i128 dividend, i128 divisor) noexcept -> i128;
[[nodiscard]] auto remainder_i128(i128 dividend, i128 divisor) noexcept -> i128;
[[nodiscard]] auto divide_u128(u128 dividend, u128 divisor) noexcept -> u128;
[[nodiscard]] auto remainder_u128(u128 dividend, u128 divisor) noexcept -> u128;

// compiler-rt's __truncsfhf2 as x86_64 Darwin callers expect it: the binary16
// encoding comes back in AX, where libgcc returns _Float16 in XMM0. Darwin
// also promotes integer results narrower than int, hence the zero-extended
// u32. The conversion rounds to nearest even whatever the rounding mode and
// raises no floating-point exceptions.
[[nodiscard]] auto truncate_to_half(f32 value) noexcept -> u32;

} // namespace logic_compat::darwin
