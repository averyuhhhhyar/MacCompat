// SPDX-License-Identifier: GPL-3.0-or-later

extern int fchown(int descriptor, unsigned int owner, unsigned int group);
extern int close(int descriptor);
extern int* __error(void);

static unsigned int decimal(const char* text)
{
    unsigned int value = 0;
    while (*text)
    {
        value = value * 10U + (unsigned int)(*text++ - '0');
    }
    return value;
}

int main(int argc, char** argv)
{
    if (argc != 5)
    {
        return 1;
    }
    const int file = (int)decimal(argv[1]);
    const int link = (int)decimal(argv[2]);
    const unsigned int owner = decimal(argv[3]);
    const unsigned int group = decimal(argv[4]);
    const unsigned int unchanged = 0xFFFFFFFFU;
    int* const error = __error();
    *error = 123;
    if (fchown(file, unchanged, group) != 0 || *error != 123 ||
        fchown(file, owner, unchanged) != 0 || *error != 123 || fchown(link, owner, group) != 0 ||
        *error != 123)
    {
        return 2;
    }
    if (close(file) != 0 || fchown(file, unchanged, unchanged) != -1 || *error != 9)
    {
        return 3;
    }
    *error = 123;
    return fchown(-100, unchanged, unchanged) == -1 && *error == 9 ? 0 : 4;
}
