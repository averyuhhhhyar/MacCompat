// SPDX-License-Identifier: GPL-3.0-or-later

extern int open(const char* path, int flags, ...);
extern int close(int descriptor);
extern int fchown(int descriptor, unsigned int owner, unsigned int group);
extern int* __error(void);
extern long write(int descriptor, const void* buffer, unsigned long size);

enum
{
    write_only = 1,
    nonblocking = 4,
    append = 8,
    shared_lock = 0x10,
    exclusive_lock = 0x20,
    nofollow = 0x100,
    create = 0x200,
    truncate_file = 0x400,
    exclusive = 0x800,
    symlink = 0x200000,
    unsupported = 0x8000,
};

static int open_with_peer(const char* path)
{
    const int reader = open(path, shared_lock);
    if (reader < 0 || close(reader))
    {
        return 7;
    }
    const int flags = write_only | create | truncate_file | exclusive_lock;
    if (open(path, flags | nonblocking, 0644) != -1 || *__error() != 35)
    {
        return 8;
    }
    const int writer = open(path, flags, 0644);
    if (writer < 0 || write(writer, "ok", 2) != 2 || close(writer))
    {
        return 9;
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 2)
    {
        return open_with_peer(argv[1]);
    }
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
