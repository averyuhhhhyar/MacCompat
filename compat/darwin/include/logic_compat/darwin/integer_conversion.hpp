// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace logic_compat::darwin
{

[[nodiscard]] long parse_long(const char* input, char** end, int base) noexcept;
[[nodiscard]] int decimal_int(const char* input) noexcept;
[[nodiscard]] long decimal_long(const char* input) noexcept;
[[nodiscard]] long long parse_bounded_integer(const char* input, long long minimum,
                                              long long maximum, const char** message) noexcept;
[[nodiscard]] long long parse_long_long(const char* input, char** end, int base) noexcept;
[[nodiscard]] unsigned long parse_unsigned_long(const char* input, char** end, int base) noexcept;
[[nodiscard]] unsigned long long parse_unsigned_long_long(const char* input, char** end,
                                                          int base) noexcept;

[[nodiscard]] long parse_wide_long(const wchar_t* input, wchar_t** end, int base) noexcept;
[[nodiscard]] long long parse_wide_long_long(const wchar_t* input, wchar_t** end,
                                             int base) noexcept;
[[nodiscard]] unsigned long parse_wide_unsigned_long(const wchar_t* input, wchar_t** end,
                                                     int base) noexcept;
[[nodiscard]] unsigned long long parse_wide_unsigned_long_long(const wchar_t* input, wchar_t** end,
                                                               int base) noexcept;

} // namespace logic_compat::darwin
