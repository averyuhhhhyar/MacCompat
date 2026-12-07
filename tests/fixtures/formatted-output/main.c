// SPDX-License-Identifier: GPL-3.0-or-later

typedef struct
{
    unsigned char prefix[16];
    short flags;
} GuestStream;

extern GuestStream* __stderrp;
extern GuestStream* fopen(const char* path, const char* mode);
extern int fclose(GuestStream* stream);
extern int fputs(const char* text, GuestStream* stream);
extern int fprintf(GuestStream* stream, const char* format, ...);
extern int vfprintf(GuestStream* stream, const char* format, __builtin_va_list arguments);
extern int ferror(GuestStream* stream);
extern void clearerr(GuestStream* stream);
extern unsigned long fread(void* bytes, unsigned long size, unsigned long count,
                           GuestStream* stream);
extern int close(int fd);
extern int* __error(void);

enum
{
    darwin_ebadf = 9,
    darwin_einval = 22,
    preserved_errno = 123,
    stream_failed = 0x40
};

static int forward(GuestStream* stream, const char* format, ...)
{
    __builtin_va_list arguments;
    __builtin_va_start(arguments, format);
    const int count = vfprintf(stream, format, arguments);
    __builtin_va_end(arguments);
    return count;
}

typedef int Print(GuestStream*, const char*, ...);

static int diagnostic(GuestStream* stream, const char* name, Print* print)
{
    int* const error = __error();
    *error = preserved_errno;
    if (fputs("libc++abi: \0ignored", stream) != sizeof("libc++abi: ") - 1 ||
        fputs("", stream) != 0 || print(stream, "") != 0 || *error != preserved_errno)
    {
        return __LINE__;
    }

    // The unsigned long long is the first argument passed on the Intel stack.
    const int count = print(stream, "\"%.*s\" %s(%lld/%llu)", 3, "tag-and-tail", name,
                            -9223372036854775807LL - 1, 18446744073709551615ULL);
    if (count != sizeof("\"tag\" orig(-9223372036854775808/18446744073709551615)") - 1 ||
        print(stream, " %% %c!\n", 0) != 6 ||
        print(stream, "[%*.*s] %d/%u ", 4, 2, "width", -7, 8U) != sizeof("[  wi] -7/8 ") - 1 ||
        fputs(0, stream) != 6 || fputs("\n", stream) != 1 || *error != preserved_errno ||
        ferror(stream))
    {
        return __LINE__;
    }
    if (print(stream, "unexpected %s: %m", name) != -1 || *error != darwin_einval)
    {
        return __LINE__;
    }
    int untouched = 37;
    *error = preserved_errno;
    if (print(stream, "unexpected: %n", &untouched) != -1 || *error != darwin_einval ||
        untouched != 37)
    {
        return __LINE__;
    }
    clearerr(stream);
    return 0;
}

static int check_and_clear_bad_fd(GuestStream* stream, GuestStream* original)
{
    if (*__error() != darwin_ebadf || !ferror(stream) ||
        (stream == original && !(original->flags & stream_failed)))
    {
        return 0;
    }
    clearerr(stream);
    *__error() = preserved_errno;
    return !ferror(stream) && (stream != original || !(original->flags & stream_failed));
}

static int write_errors(GuestStream* stream, GuestStream* original)
{
    *__error() = preserved_errno;
    if (fprintf(stream, "%s", "bad") != -1 || !check_and_clear_bad_fd(stream, original))
    {
        return __LINE__;
    }
    if (forward(stream, "%s", "bad") != -1 || !check_and_clear_bad_fd(stream, original))
    {
        return __LINE__;
    }
    if (fputs("bad", stream) != -1 || !check_and_clear_bad_fd(stream, original))
    {
        return __LINE__;
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc != 2 || !__stderrp)
    {
        return __LINE__;
    }
    GuestStream* const original = __stderrp;
    GuestStream* const file = fopen(argv[1], "wb");
    if (!file || file == original)
    {
        return __LINE__;
    }
    __stderrp = file;
    char byte;
    *__error() = preserved_errno;
    if (fread(&byte, 1, 1, original) != 0 || !check_and_clear_bad_fd(original, original) ||
        fread(&byte, 1, 1, __stderrp) != 0 || !check_and_clear_bad_fd(__stderrp, original))
    {
        return __LINE__;
    }
    Print* const printers[] = {fprintf, forward};
    for (unsigned i = 0; i < sizeof(printers) / sizeof(printers[0]); ++i)
    {
        const int saved = diagnostic(original, "orig\0ignored", printers[i]);
        if (saved)
        {
            return saved;
        }
        const int redirected = diagnostic(__stderrp, "file\0ignored", printers[i]);
        if (redirected)
        {
            return redirected;
        }
    }
    __stderrp = original;
    if (fclose(file) != 0)
    {
        return __LINE__;
    }
    GuestStream* const reader = fopen(argv[1], "rb");
    if (!reader)
    {
        return __LINE__;
    }
    const int rejected = write_errors(reader, original);
    if (rejected)
    {
        return rejected;
    }
    if (fclose(reader) != 0 || close(2) != 0)
    {
        return __LINE__;
    }
    return write_errors(original, original);
}
