// SPDX-License-Identifier: GPL-3.0-or-later
// The fixture's libSystem stub declares both imports; the host provides neither.
extern int maccompat_absent_function(int value);
extern int maccompat_absent_data;

#if defined(TAKE_ADDRESS)
int (*absent_pointer)(int) = maccompat_absent_function;
#endif

int main(int argc, char** argv)
{
    (void)argv;
#if defined(READ_DATA)
    if (argc > 2)
    {
        return maccompat_absent_data;
    }
#endif
    if (argc > 1)
    {
        return maccompat_absent_function(argc);
    }
    return 42;
}
