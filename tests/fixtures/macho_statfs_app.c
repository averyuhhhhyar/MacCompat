// SPDX-License-Identifier: GPL-3.0-or-later
struct volume
{
    unsigned block_size;
    int io_size;
    unsigned long long blocks, free_blocks, available_blocks, files, free_files;
    int fsid[2];
    unsigned owner, type, flags, subtype;
    char type_name[16], mounted_on[1024], mounted_from[1024];
    unsigned extended_flags, reserved[7];
};
_Static_assert(sizeof(struct volume) == 2168 && _Alignof(struct volume) == 8, "Intel statfs64");
_Static_assert(__builtin_offsetof(struct volume, flags) == 0x40, "Sparkle mount flags");
extern int statfs(const char*, struct volume*) __asm__("_statfs$INODE64");
extern int* __error(void);
extern long write(int, const void*, unsigned long);

int main(int argc, char** argv)
{
    if (argc != 4)
    {
        return 1;
    }
    struct
    {
        unsigned long before;
        struct volume data;
        unsigned long after;
    } guarded;
    guarded.before = guarded.after = 0xfeedface;
    int* error = __error();
    *error = 123;
    if (statfs(argv[1], &guarded.data) != 0 || *error != 123 || guarded.before != 0xfeedface ||
        guarded.after != 0xfeedface ||
        write(9, &guarded.data, sizeof(guarded.data)) != sizeof(guarded.data))
    {
        return 2;
    }
    guarded.data.flags = 0xdeadbeef;
    if (statfs(argv[2], &guarded.data) != -1 || *error != 2 || guarded.data.flags != 0xdeadbeef)
    {
        return 3;
    }
    if (statfs(argv[3], &guarded.data) != -1 || *error != 62)
    {
        return 4;
    }
    if (statfs((const char*)1, &guarded.data) != -1 || *error != 14)
    {
        return 5;
    }
    if (statfs(argv[1], (struct volume*)1) != -1 || *error != 14)
    {
        return 6;
    }
    char long_path[1025];
    for (unsigned i = 0; i < 1024; ++i)
    {
        long_path[i] = '/';
    }
    long_path[1024] = '\0';
    if (statfs(long_path, &guarded.data) != -1 || *error != 63)
    {
        return 7;
    }
    long_path[1023] = '\0';
    return statfs(long_path, &guarded.data) == 0 && *error == 63 ? 0 : 8;
}
