/*-
 * Copyright (c) 1990, 1993
 *	The Regents of the University of California.  All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 4. Neither the name of the University nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */
#pragma once

#include <limits>
#include <type_traits>

namespace darling_libc
{

constexpr unsigned digit_value(int c) noexcept
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }
    if (c >= 'A' && c <= 'Z')
    {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'z')
    {
        return c - 'a' + 10;
    }
    return 36;
}

template <typename Integer, typename Char>
Integer strtointeger(const Char* input, Char** end, int base, int& guest_errno) noexcept
{
    constexpr int darwin_einval = 22;
    constexpr int darwin_erange = 34;
    if (end)
    {
        *end = const_cast<Char*>(input);
    }
    if (base != 0 && (base < 2 || base > 36))
    {
        guest_errno = darwin_einval;
        return 0;
    }

    const Char* cursor = input;
    while (*cursor == ' ' || (*cursor >= '\t' && *cursor <= '\r'))
    {
        ++cursor;
    }
    const bool negative = *cursor == '-';
    if (negative || *cursor == '+')
    {
        ++cursor;
    }
    // Darwin wcsto* consumes the prefix even without a hex digit (then no conversion).
    if ((base == 0 || base == 16) && cursor[0] == '0' && (cursor[1] == 'x' || cursor[1] == 'X') &&
        (std::is_same_v<Char, wchar_t> || digit_value(cursor[2]) < 16))
    {
        cursor += 2;
        base = 16;
    }
    else if (base == 0)
    {
        base = *cursor == '0' ? 8 : 10;
    }

    using Unsigned = std::make_unsigned_t<Integer>;
    using Limits = std::numeric_limits<Integer>;
    const Unsigned limit = static_cast<Unsigned>(Limits::max()) + (Limits::is_signed && negative);
    const unsigned radix = static_cast<unsigned>(base);
    const Unsigned cutoff = limit / radix;
    const Unsigned cutlim = limit % radix;
    const Char* const digits = cursor;
    Unsigned magnitude = 0;
    bool overflow = false;
    for (;; ++cursor)
    {
        const unsigned digit = digit_value(*cursor);
        if (digit >= radix)
        {
            break;
        }
        if (magnitude > cutoff || (magnitude == cutoff && digit > cutlim))
        {
            overflow = true;
        }
        else if (!overflow)
        {
            magnitude = magnitude * radix + digit;
        }
    }
    if (cursor == digits)
    {
        guest_errno = darwin_einval;
        return 0;
    }
    if (end)
    {
        *end = const_cast<Char*>(cursor);
    }
    if (overflow)
    {
        guest_errno = darwin_erange;
        return Limits::is_signed && negative ? Limits::min() : Limits::max();
    }
    return static_cast<Integer>(negative ? -magnitude : magnitude);
}

} // namespace darling_libc
