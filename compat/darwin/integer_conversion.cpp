// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/integer_conversion.hpp>
#include <logic_compat/darwin/io.hpp>

#include <strtointeger.hpp>

namespace logic_compat::darwin
{

static_assert(sizeof(int) == 4 && sizeof(long) == 8 && sizeof(long long) == 8);

long parse_long(const char* input, char** end, int base) noexcept
{
    return darling_libc::strtointeger<long>(input, end, base, *logic_compat_darwin_error());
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

} // namespace logic_compat::darwin
