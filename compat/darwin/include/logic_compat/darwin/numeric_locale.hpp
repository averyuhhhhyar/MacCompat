// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace logic_compat::darwin
{

// Intel locale_t is an opaque pointer-sized argument. Its bits never name a host locale.
using LocaleHandle = std::uintptr_t;

// One per exclusive guest launch; unfreed handles expire after its last guest callback.
class NumericLocaleScope
{
  public:
    NumericLocaleScope();
    ~NumericLocaleScope();
    NumericLocaleScope(const NumericLocaleScope&) = delete;
    NumericLocaleScope& operator=(const NumericLocaleScope&) = delete;
};

[[nodiscard]] LocaleHandle create_numeric_locale(int mask, const char* name,
                                                 LocaleHandle base) noexcept;
[[nodiscard]] int free_numeric_locale(LocaleHandle locale) noexcept;
[[nodiscard]] float parse_locale_float(const char* input, char** end, LocaleHandle locale) noexcept;
[[nodiscard]] double parse_locale_double(const char* input, char** end,
                                         LocaleHandle locale) noexcept;
[[nodiscard]] long double parse_locale_long_double(const char* input, char** end,
                                                   LocaleHandle locale) noexcept;

[[nodiscard]] auto multibyte_max_length(LocaleHandle locale) noexcept -> int;
[[nodiscard]] auto mask_rune(int rune, unsigned long mask, LocaleHandle locale) noexcept -> int;
[[nodiscard]] auto lowercase_rune(int rune, LocaleHandle locale) noexcept -> int;
[[nodiscard]] auto uppercase_rune(int rune, LocaleHandle locale) noexcept -> int;

} // namespace logic_compat::darwin
