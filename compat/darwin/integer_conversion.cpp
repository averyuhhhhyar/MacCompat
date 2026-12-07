// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/integer_conversion.hpp>
#include <logic_compat/darwin/io.hpp>

#include <strtointeger.hpp>
#include <strtonum.hpp>

namespace logic_compat::darwin
{

static_assert(sizeof(int) == 4 && sizeof(long) == 8 && sizeof(long long) == 8);
static_assert(sizeof(wchar_t) == 4 && alignof(wchar_t) == 4 && wchar_t(-1) < 0);

long parse_long(const char* input, char** end, int base) noexcept
{
    return darling_libc::strtointeger<long>(input, end, base, *logic_compat_darwin_error());
}

int decimal_int(const char* input) noexcept
{
    return static_cast<int>(parse_long(input, nullptr, 10));
}

long decimal_long(const char* input) noexcept
{
    return parse_long(input, nullptr, 10);
}

long long parse_bounded_integer(const char* input, long long minimum, long long maximum,
                                const char** message) noexcept
{
    return darling_libc::strtonum(input, minimum, maximum, message, *logic_compat_darwin_error());
}

long long parse_long_long(const char* input, char** end, int base) noexcept
{
    return darling_libc::strtointeger<long long>(input, end, base, *logic_compat_darwin_error());
}

unsigned long parse_unsigned_long(const char* input, char** end, int base) noexcept
{
    return darling_libc::strtointeger<unsigned long>(input, end, base,
                                                     *logic_compat_darwin_error());
}

unsigned long long parse_unsigned_long_long(const char* input, char** end, int base) noexcept
{
    return darling_libc::strtointeger<unsigned long long>(input, end, base,
                                                          *logic_compat_darwin_error());
}

long parse_wide_long(const wchar_t* input, wchar_t** end, int base) noexcept
{
    return darling_libc::strtointeger<long>(input, end, base, *logic_compat_darwin_error());
}

long long parse_wide_long_long(const wchar_t* input, wchar_t** end, int base) noexcept
{
    return darling_libc::strtointeger<long long>(input, end, base, *logic_compat_darwin_error());
}

unsigned long parse_wide_unsigned_long(const wchar_t* input, wchar_t** end, int base) noexcept
{
    return darling_libc::strtointeger<unsigned long>(input, end, base,
                                                     *logic_compat_darwin_error());
}

unsigned long long parse_wide_unsigned_long_long(const wchar_t* input, wchar_t** end,
                                                 int base) noexcept
{
    return darling_libc::strtointeger<unsigned long long>(input, end, base,
                                                          *logic_compat_darwin_error());
}

} // namespace logic_compat::darwin
