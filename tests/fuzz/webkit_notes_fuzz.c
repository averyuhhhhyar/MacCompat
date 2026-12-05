// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/appkit/gnustep/webkit_notes.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void verify_text(void* context, const char* text, size_t length)
{
    size_t* output = context;
    if (length > logic_notes_output_limit - *output || memchr(text, '\0', length))
    {
        abort();
    }
    *output += length;
}

int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    size_t output = 0;
    (void)logic_compat_extract_html_notes((const char*)data, size, verify_text, &output);
    return 0;
}
