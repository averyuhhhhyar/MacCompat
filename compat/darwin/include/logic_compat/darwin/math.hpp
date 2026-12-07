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
        // GCC models some of these functions, cos and sin among them, as never
        // writing errno and would drop a plain restoring store; glibc does set
        // it for them. A volatile access is always performed.
        volatile int& host_errno = errno;
        const int previous_errno = host_errno;
        const Result result = host_function(arguments...);
        host_errno = previous_errno;
        return result;
    }
};

[[nodiscard]] auto power(f64 base, f64 exponent) noexcept -> f64;
[[nodiscard]] auto classify_double(f64 value) noexcept -> int;

// compiler-rt's 128-bit division entry points: C's truncating division.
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
