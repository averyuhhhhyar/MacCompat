// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat::darwin
{

struct RuneEntry;
struct RuneCharClass;

struct RuneRange
{
    i32 count;
    RuneEntry* entries;
};

struct RuneLocale
{
    char magic[8];
    char encoding[32];
    i32 (*get_rune)(const char*, usize, const char**);
    i32 (*put_rune)(i32, char*, usize, char**);
    i32 invalid_rune;
    u32 rune_type[256];
    i32 map_lower[256];
    i32 map_upper[256];
    RuneRange extended_type;
    RuneRange extended_lower;
    RuneRange extended_upper;
    void* variable;
    i32 variable_length;
    i32 class_count;
    RuneCharClass* classes;
};

extern constinit RuneLocale default_rune_locale;

} // namespace logic_compat::darwin
