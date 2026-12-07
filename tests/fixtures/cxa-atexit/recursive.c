// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

static void drain_again(void* argument)
{
    static int entered;
    if (entered++)
    {
        write_byte("!");
        return;
    }
    write_byte("<");
    __cxa_finalize(argument);
    write_byte(">");
}

int main(void)
{
    if (__cxa_atexit(write_byte, "a", &__dso_handle) != 0 ||
        __cxa_atexit(drain_again, &__dso_handle, &__dso_handle) != 0)
    {
        return 1;
    }
    __cxa_finalize(&__dso_handle);
    write_byte("|");
    __cxa_finalize(&__dso_handle);
    write_byte("/");
    finalize_library();
    return 73;
}
