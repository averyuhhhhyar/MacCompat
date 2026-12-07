// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat::darwin
{

// Intel locale_t is opaque. Its bits never name a host locale.
using LocaleHandle = uptr;

// Owned handles expire after the last guest callback of this exclusive launch.
class LocaleScope
{
  public:
    LocaleScope();
    ~LocaleScope();
    LocaleScope(const LocaleScope&) = delete;
    LocaleScope& operator=(const LocaleScope&) = delete;
};

[[nodiscard]] auto create_locale(i32 mask, const char* name, LocaleHandle base) noexcept
    -> LocaleHandle;
[[nodiscard]] auto free_locale(LocaleHandle locale) noexcept -> i32;
[[nodiscard]] auto multibyte_max_length(LocaleHandle locale) noexcept -> i32;
[[nodiscard]] auto lowercase_rune(i32 rune, LocaleHandle locale) noexcept -> i32;
[[nodiscard]] auto uppercase_rune(i32 rune, LocaleHandle locale) noexcept -> i32;

} // namespace logic_compat::darwin
