// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace logic_compat::darwin
{

[[nodiscard]] long parse_long(const char* input, char** end, int base) noexcept;
[[nodiscard]] long long parse_long_long(const char* input, char** end, int base) noexcept;
[[nodiscard]] unsigned long parse_unsigned_long(const char* input, char** end, int base) noexcept;
[[nodiscard]] unsigned long long parse_unsigned_long_long(const char* input, char** end,
                                                          int base) noexcept;

} // namespace logic_compat::darwin
