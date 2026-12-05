// SPDX-License-Identifier: GPL-3.0-or-later
extern _Noreturn void __assert_rtn(const char* function, const char* file, int line,
                                   const char* expression);

int main(int argc, const char* argv[])
{
    if (argc != 2)
    {
        return 1;
    }
    switch (argv[1][0])
    {
    case 'l':
        __assert_rtn((const char*)-1L, "fixture.c", 42, "legacy condition");
    case 'n':
        __assert_rtn((const char*)0, "fixture.c", 43, "unnamed condition");
    case 'm':
        __assert_rtn("check_fixture", "fixture.c", 44, "modern condition");
    default:
        return 1;
    }
}
