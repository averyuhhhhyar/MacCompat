// SPDX-License-Identifier: GPL-3.0-or-later

typedef struct GuestStream GuestStream;
extern GuestStream* fopen(const char* path, const char* mode);
extern int fclose(GuestStream* stream);
extern int fileno(GuestStream* stream);
extern unsigned long fwrite(const void* data, unsigned long size, unsigned long count,
                            GuestStream* stream);
extern unsigned long fread(void* buffer, unsigned long size, unsigned long count,
                           GuestStream* stream);
extern int fseek(GuestStream* stream, long offset, int origin);
extern long ftell(GuestStream* stream);
extern void rewind(GuestStream* stream);
extern long write(int descriptor, const void* buffer, unsigned long length);
extern int memcmp(const void* left, const void* right, unsigned long length);
extern int* __error(void);

static const char payload[] = "buffered guest output\n";

static int check_close(const char* path, int expected_error)
{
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

static int check_read(GuestStream* stream)
{
    const long bytes = sizeof(payload) - 1;
    const long wide_offset = 5L << 30;
    char buffer[sizeof(payload) + 2];
    int* const error = __error();
    if (fseek(stream, wide_offset, 0) != 0 || ftell(stream) != wide_offset ||
        fseek(stream, 0, 2) != 0 || ftell(stream) != bytes || fseek(stream, -2, 1) != 0 ||
        ftell(stream) != bytes - 2)
    {
        return 23;
    }
    rewind(stream);
    if (ftell(stream) != 0 ||
        fread(buffer, 4, sizeof(buffer) / 4, stream) != (unsigned long)(bytes / 4) ||
        memcmp(buffer, payload, (unsigned long)(bytes / 4 * 4)) != 0 || ftell(stream) != bytes ||
        fread(buffer, 1, 1, stream) != 0 || *error != 123)
    {
        return 24;
    }
    rewind(stream);
    if (fread(buffer, 1, 1, stream) != 1 || buffer[0] != payload[0] ||
        fread(0, 0, 1, stream) != 0 || *error != 123 || fread(buffer, 2, ~0UL, stream) != 0 ||
        *error != 22 || ftell(stream) != 1)
    {
        return 25;
    }
    *error = 123;
    if (fseek(stream, 0, 3) != -1 || *error != 22 || ftell(stream) != 1)
    {
        return 26;
    }
    *error = 123;
    return 0;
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
    if (!input)
    {
        return 20;
    }
    const int read_status = check_read(input);
    if (fclose(input) != 0 || *error != 123 || read_status)
    {
        return read_status ? read_status : 20;
    }
    if (fopen(argv[2], "r") || *error != 2 || fopen(argv[1], "invalid") || *error != 22)
    {
        return 21;
    }
    return fclose((GuestStream*)0) == -1 && *error == 14 ? 0 : 22;
}
