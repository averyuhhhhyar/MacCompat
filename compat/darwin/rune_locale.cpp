// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/rune_locale.hpp>

#include <cstddef>

namespace logic_compat::darwin
{

static_assert(sizeof(RuneRange) == 16 && alignof(RuneRange) == 8);
static_assert(offsetof(RuneRange, count) == 0 && offsetof(RuneRange, entries) == 8);
static_assert(sizeof(RuneLocale) == 3208 && alignof(RuneLocale) == 8);
static_assert(offsetof(RuneLocale, magic) == 0 && offsetof(RuneLocale, encoding) == 0x008);
static_assert(offsetof(RuneLocale, get_rune) == 0x028 && offsetof(RuneLocale, put_rune) == 0x030);
static_assert(offsetof(RuneLocale, invalid_rune) == 0x038 &&
              offsetof(RuneLocale, rune_type) == 0x03c);
static_assert(offsetof(RuneLocale, map_lower) == 0x43c && offsetof(RuneLocale, map_upper) == 0x83c);
static_assert(offsetof(RuneLocale, extended_type) == 0xc40);
static_assert(offsetof(RuneLocale, extended_lower) == 0xc50 &&
              offsetof(RuneLocale, extended_upper) == 0xc60);
static_assert(offsetof(RuneLocale, variable) == 0xc70 &&
              offsetof(RuneLocale, variable_length) == 0xc78);
static_assert(offsetof(RuneLocale, class_count) == 0xc7c && offsetof(RuneLocale, classes) == 0xc80);

constinit RuneLocale default_rune_locale = {
#include "default_rune_locale.inc"
};

} // namespace logic_compat::darwin
