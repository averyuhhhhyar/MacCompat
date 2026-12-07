/*
 * Copyright (c) 2004 Ted Unangst and Todd Miller
 * All rights reserved.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
#pragma once

#include "strtointeger.hpp"

namespace darling_libc
{

inline long long strtonum(const char* input, long long minimum, long long maximum,
                          const char** message, int& guest_errno) noexcept
{
    const char* error = "invalid";
    int error_number = 22;
    long long value = 0;
    if (minimum <= maximum)
    {
        char* end = nullptr;
        int parse_error = 0;
        value = strtointeger<long long>(input, &end, 10, parse_error);
        if (end != input && *end == '\0')
        {
            error_number = 34;
            if (value < minimum || (parse_error && value == std::numeric_limits<long long>::min()))
            {
                error = "too small";
            }
            else if (value > maximum || (parse_error && value == std::numeric_limits<long long>::max()))
            {
                error = "too large";
            }
            else
            {
                error = nullptr;
            }
        }
    }
    if (message)
    {
        *message = error;
    }
    if (error)
    {
        guest_errno = error_number;
        return 0;
    }
    return value;
}

} // namespace darling_libc
