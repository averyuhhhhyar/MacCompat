// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdio.h>

int maccompat_elf_test_data = 6;

int maccompat_elf_test_print(const char* text)
{
    return puts(text);
}
