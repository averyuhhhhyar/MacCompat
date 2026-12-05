// SPDX-License-Identifier: GPL-3.0-or-later

extern int open(const char* path, int flags, ...);
extern int close(int descriptor);
extern int fchown(int descriptor, unsigned int owner, unsigned int group);
extern int* __error(void);
extern long write(int descriptor, const void* buffer, unsigned long size);

enum
{
    write_only = 1,
    append = 8,
    nofollow = 0x100,
    create = 0x200,
    exclusive = 0x800,
    symlink = 0x200000,
    unsupported = 0x8000,
};

int main(void)
{
    int* const error = __error();
    *error = 123;
    int descriptor = open("open-created", write_only | create | exclusive, 0640);
    if (descriptor < 0 || *error != 123 || write(descriptor, "a", 1) != 1 || close(descriptor))
    {
        return 1;
    }
    if (open("open-created", write_only | create | exclusive, 0640) != -1 || *error != 17)
    {
        return 2;
    }
    *error = 123;
    descriptor = open("open-created", write_only | append);
    if (descriptor < 0 || *error != 123 || write(descriptor, "b", 1) != 1 || close(descriptor))
    {
        return 3;
    }
    if (open("open-link", nofollow) != -1 || *error != 62 || open("open-link", 0) != -1 ||
        *error != 2)
    {
        return 4;
    }
    *error = 123;
    descriptor = open("open-link", symlink);
    if (descriptor < 0 || *error != 123 || fchown(descriptor, ~0U, ~0U) != 0 || *error != 123 ||
        close(descriptor))
    {
        return 5;
    }
    return open("open-created", unsupported) == -1 && *error == 22 ? 0 : 6;
}
