// SPDX-License-Identifier: GPL-3.0-or-later

typedef struct GuestStream GuestStream;
extern GuestStream* fopen(const char*, const char*);
extern int fclose(GuestStream*);
extern unsigned long fread(void*, unsigned long, unsigned long, GuestStream*);
extern int fputc(int, GuestStream*);
extern int ferror(GuestStream*);
extern void clearerr(GuestStream*);
extern int* __error(void);
extern int open(const char*, int, ...);
extern long write(int, const void*, unsigned long);
extern int close(int);

static int read_to_end(GuestStream* stream)
{
    char bytes[2];
    return fread(bytes, 1, sizeof(bytes), stream) == 1 && bytes[0] == 'a' && !ferror(stream);
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        return 1;
    }
    GuestStream* first = fopen(argv[1], "rb");
    GuestStream* second = fopen(argv[1], "rb");
    if (!first || !second || !read_to_end(first) || !read_to_end(second))
    {
        return 2;
    }
    int* error = __error();
    if (fputc('!', first) != -1 || *error != 9 || !ferror(first))
    {
        return 3;
    }
    const int write_append = 0x9; // Darwin O_WRONLY | O_APPEND
    int fd = open(argv[1], write_append);
    if (fd < 0 || write(fd, "b", 1) != 1 || close(fd) != 0)
    {
        return 4;
    }
    char byte = 0;
    if (fread(&byte, 1, 1, first) || fread(&byte, 1, 1, second))
    {
        return 5;
    }
    *error = 123;
    clearerr(first);
    if (*error != 123 || ferror(first) || fread(&byte, 1, 1, first) != 1 || byte != 'b' ||
        fread(&byte, 1, 1, second) != 0)
    {
        return 6;
    }
    clearerr(second);
    if (fread(&byte, 1, 1, second) != 1 || byte != 'b')
    {
        return 7;
    }
    return fclose(first) == 0 && fclose(second) == 0 ? 0 : 8;
}
