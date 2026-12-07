// SPDX-License-Identifier: GPL-3.0-or-later

typedef __SIZE_TYPE__ size_type;
extern void* malloc(size_type size);
extern void* calloc(size_type count, size_type size);
extern void* realloc(void* block, size_type size);
extern void free(void* block);
extern int* __error(void);

int main(int argc, char** argv)
{
    if (argc != 2 || !argv[1][0] || argv[1][1])
    {
        return 1;
    }
    // Larger than the Intel user address space, without relying on memory pressure.
    const size_type impossible = (size_type)1 << 60;
    int* const error = __error();
    *error = 123;
    switch (argv[1][0])
    {
    case 'm':
        return !malloc(impossible) && *error == 12 ? 73 : 11;
    case 'c':
        return !calloc(impossible, 16) && *error == 12 ? 73 : 12;
    case 'r':
    {
        unsigned char* original = malloc(16);
        if (!original || *error != 123)
        {
            return 13;
        }
        original[0] = 0x17;
        original[15] = 0x83;
        unsigned char* replacement = realloc(original, impossible);
        if (replacement)
        {
            free(replacement);
            return 14;
        }
        const int preserved = *error == 12 && original[0] == 0x17 && original[15] == 0x83;
        free(original);
        return preserved ? 73 : 15;
    }
    default:
        return 2;
    }
}
