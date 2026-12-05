// SPDX-License-Identifier: GPL-3.0-or-later

typedef struct GuestStream GuestStream;
extern GuestStream* fopen(const char* path, const char* mode);
extern int fclose(GuestStream* stream);
extern int fileno(GuestStream* stream);
extern unsigned long fwrite(const void* data, unsigned long size, unsigned long count,
                            GuestStream* stream);
extern long write(int descriptor, const void* buffer, unsigned long length);
extern int* __error(void);

static int check_close(const char* path, int expected_error)
{
    static const char payload[] = "buffered guest output\n";
    const unsigned long size = sizeof(payload) - 1;
    int* const error = __error();
    *error = 123;
    GuestStream* const stream = fopen(path, "w");
    if (!stream || *error != 123)
    {
        return 2;
    }
    const int fd = fileno(stream);
    if (fd < 0 || fwrite(payload, 1, size, stream) != size || *error != 123)
    {
        return 3;
    }
    const int status = fclose(stream);
    if (status != (expected_error ? -1 : 0) || *error != (expected_error ? expected_error : 123))
    {
        return 4;
    }
    return write(fd, payload, 1) == -1 && *error == 9 ? 0 : 5;
}

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        return 1;
    }
    const int output = check_close(argv[1], 0);
    if (output)
    {
        return output;
    }
    const int full = check_close("/dev/full", 28);
    if (full)
    {
        return 10 + full;
    }

    int* const error = __error();
    *error = 123;
    GuestStream* const input = fopen(argv[1], "rb");
    if (!input || fclose(input) != 0 || *error != 123)
    {
        return 20;
    }
    if (fopen(argv[2], "r") || *error != 2 || fopen(argv[1], "invalid") || *error != 22)
    {
        return 21;
    }
    return fclose((GuestStream*)0) == -1 && *error == 14 ? 0 : 22;
}
