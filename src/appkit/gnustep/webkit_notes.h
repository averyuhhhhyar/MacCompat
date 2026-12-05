// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    enum
    {
        logic_notes_input_limit = 256 * 1024,
        logic_notes_output_limit = 512 * 1024,
    };

    typedef void (*LogicNotesAppend)(void* context, const char* text, size_t length);

    bool logic_compat_extract_html_notes(const char* bytes, size_t length, LogicNotesAppend append,
                                         void* context);

#ifdef __cplusplus
}
#endif
