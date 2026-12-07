// SPDX-License-Identifier: GPL-3.0-or-later
extern _Noreturn void abort(void);
extern _Noreturn void binder(void) __asm__("dyld_stub_binder");

int main(int argc, char** argv)
{
    if (argc != 2)
        return 1;
    if (argv[1][0] == 'a')
        abort();
    if (argv[1][0] == 'b')
        binder();
    return 2;
}
