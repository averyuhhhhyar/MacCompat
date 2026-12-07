// SPDX-License-Identifier: GPL-3.0-or-later

extern int removexattr(const char*, const char*, int);
extern int* __error(void);

int main(int argc, char** argv)
{
    if (argc != 5)
    {
        return 1;
    }
    const char* file = argv[1];
    const char* dangling_link = argv[2];
    int* error = __error();
    *error = 123;
    if (removexattr(file, argv[3], 0) != 0 || *error != 123 ||
        removexattr(file, argv[4], 0) != -1 || *error != 63)
    {
        return 2;
    }
    static const char* const invalid[] = {
        "\xff",         "\x80",         "\xc0\xaf",     "\xe0\x80\x80",     "\xe2!\x80", "\xf0\x9f",
        "\xed\xa0\x80", "\xef\xbf\xbe", "\xef\xbf\xbf", "\xf4\x90\x80\x80", ""};
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i)
    {
        if (removexattr(file, invalid[i], 0) != -1 || *error != 22)
        {
            return 10 + (int)i;
        }
    }
    // Lookup precedes vnode name validation; NOFOLLOW selects the link itself.
    if (removexattr(dangling_link, invalid[0], 0) != -1 || *error != 2 ||
        removexattr(dangling_link, invalid[0], 1) != -1 || *error != 22 ||
        removexattr(dangling_link, "", 0) != -1 || *error != 2 ||
        removexattr("/dev/null", invalid[0], 0) != -1 || *error != 1)
    {
        return 3;
    }
    return 0;
}
