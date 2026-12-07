// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

extern _Noreturn void exit(int status);

static int register_main_byte(char* byte)
{
    // The callback lives in the dylib; this registration belongs to the executable.
    return __cxa_atexit(write_byte, byte, &__dso_handle);
}

static void register_during_callback(void* argument)
{
    write_byte(argument);
    if (register_main_byte("d") != 0)
    {
        write_byte("!");
    }
}

int main(int argc, char** argv)
{
    if (argc != 2 || (argv[1][0] != 'R' && argv[1][0] != 'X'))
    {
        return 1;
    }
    if (register_main_byte("a") != 0 || register_library_byte("b") != 0 ||
        __cxa_atexit(register_during_callback, "c", &__dso_handle) != 0)
    {
        return 2;
    }
    finalize_library();
    write_byte("|");
    finalize_library();

    if (register_library_byte("e") != 0)
    {
        return 3;
    }
    __cxa_finalize(0);
    write_byte("|");
    __cxa_finalize(0);

    if (register_main_byte("f") != 0 || register_library_byte("g") != 0 ||
        register_main_byte("h") != 0)
    {
        return 4;
    }
    write_byte(argv[1]);
    if (argv[1][0] == 'X')
    {
        exit(73);
    }
    return 73;
}
