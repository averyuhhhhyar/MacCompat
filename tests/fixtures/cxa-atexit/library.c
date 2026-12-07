// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

extern long write(int fd, const void* data, unsigned long size);

void write_byte(void* argument)
{
    (void)write(1, argument, 1);
}

int register_library_byte(char* byte)
{
    return __cxa_atexit(write_byte, byte, &__dso_handle);
}

void finalize_library(void)
{
    __cxa_finalize(&__dso_handle);
}

__attribute__((constructor)) static void initialize(void)
{
    if (register_library_byte("i") != 0)
    {
        write_byte("!");
    }
}
