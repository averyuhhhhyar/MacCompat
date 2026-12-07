// SPDX-License-Identifier: GPL-3.0-or-later
extern int stat_path(const char*, void*) __asm__("_stat$INODE64");
extern int stat_link(const char*, void*) __asm__("_lstat$INODE64");
extern int stat_fd(int, void*) __asm__("_fstat$INODE64");
extern int open(const char*, int, ...);
extern int close(int);
extern long write(int, const void*, unsigned long);
extern int* __error(void);

struct guarded
{
    unsigned long before;
    unsigned char status[144];
    unsigned long after;
};

static void fill_status(struct guarded* record)
{
    for (unsigned i = 0; i < sizeof(record->status); ++i)
    {
        record->status[i] = 0xa5;
    }
}

static int emit(int status, struct guarded* record)
{
    if (status != 0 || *__error() != 123 || record->before != 0x1234feed ||
        record->after != 0xcafe9876 ||
        write(9, record->status, sizeof(record->status)) != sizeof(record->status))
    {
        return 0;
    }
    fill_status(record);
    *__error() = 123;
    return 1;
}

int main(int argc, char** argv)
{
    if (argc != 9)
    {
        return 1;
    }
    struct guarded record = {0x1234feed, {0}, 0xcafe9876};
    int* error = __error();
    *error = 123;
    // /proc/mounts is a symbolic link to the process's mount table.
    if (stat_path("/proc/mounts", record.status) || (record.status[5] & 0xf0) != 0x80 ||
        stat_link("/proc/mounts", record.status) || (record.status[5] & 0xf0) != 0xa0 ||
        *error != 123)
    {
        return 10;
    }
    fill_status(&record);
    if (!emit(stat_path(argv[2], record.status), &record) ||
        !emit(stat_link(argv[2], record.status), &record) ||
        !emit(stat_path(argv[3], record.status), &record) ||
        !emit(stat_link("/dev/null", record.status), &record))
    {
        return 2;
    }
    const int fd = open(argv[1], 0);
    if (fd < 0 || !emit(stat_fd(fd, record.status), &record) || close(fd))
    {
        return 3;
    }
    // Darwin O_SYMLINK gives an fd for the final link itself.
    const int link_fd = open(argv[2], 0x200000);
    if (link_fd < 0 || !emit(stat_fd(link_fd, record.status), &record) || close(link_fd))
    {
        return 4;
    }
    if (!emit(stat_link(argv[5], record.status), &record))
    {
        return 5;
    }
    const int device = open("/dev/null", 0);
    if (device < 0 || !emit(stat_fd(device, record.status), &record) || close(device))
    {
        return 11;
    }
    if (!emit(stat_path(argv[1], record.status), &record) ||
        !emit(stat_link(argv[7], record.status), &record) ||
        !emit(stat_path(argv[8], record.status), &record) ||
        !emit(stat_link(argv[8], record.status), &record) ||
        !emit(stat_fd(8, record.status), &record))
    {
        return 12;
    }
    if (stat_path(argv[4], record.status) != -1 || *error != 2 ||
        stat_path(argv[5], record.status) != -1 || *error != 2 ||
        stat_path(argv[6], record.status) != -1 || *error != 62 ||
        stat_fd(link_fd, record.status) != -1 || *error != 9 ||
        stat_fd(-100, record.status) != -1 || *error != 9 || stat_path("", record.status) != -1 ||
        *error != 2 || stat_link((const char*)1, record.status) != -1 || *error != 14 ||
        stat_path("/dev/null", (void*)1) != -1 || *error != 14)
    {
        return 6;
    }
    char long_path[1025];
    for (unsigned i = 0; i < sizeof(long_path) - 1; ++i)
    {
        long_path[i] = '/';
    }
    long_path[1024] = '\0';
    if (stat_path(long_path, record.status) != -1 || *error != 63)
    {
        return 7;
    }
    for (unsigned i = 0; i < sizeof(record.status); ++i)
    {
        if (record.status[i] != 0xa5)
        {
            return 8;
        }
    }
    return record.before == 0x1234feed && record.after == 0xcafe9876 ? 73 : 9;
}
