// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct GuestFile GuestFile;
extern GuestFile* __stdinp;
extern GuestFile* __stdoutp;
extern GuestFile* __stderrp;
extern int printf(const char* format, ...);
extern int vprintf(const char* format, __builtin_va_list arguments);
extern int puts(const char* text);
extern int putchar(int character);
extern int fflush(GuestFile* stream);
extern int ferror(GuestFile* stream);
extern void clearerr(GuestFile* stream);
extern int* __error(void);
extern int close(int fd);
extern long write(int fd, const void* bytes, unsigned long count);
extern unsigned long fread(void* bytes, unsigned long size, unsigned long count, GuestFile* stream);

static int forward(const char* format, ...)
{
    __builtin_va_list arguments;
    __builtin_va_start(arguments, format);
    const int result = vprintf(format, arguments);
    __builtin_va_end(arguments);
    return result;
}

static int check_output(void)
{
    if (printf("P\t\"%s\" %% %c\n", "\\", 0) != sizeof("P\t\"\\\" % \0\n") - 1 ||
        forward("V[%*.*s] %d %u %lld:%#x\n", 4, 2, "A%B", -7, 8U, -9000000000LL, 31U) !=
            sizeof("V[  A%] -7 8 -9000000000:0x1f\n") - 1 ||
        puts("line %n\0ignored") != '\n' || puts("") != '\n' || putchar(-2) != 254 ||
        putchar(256) != 0 || printf("") != 0 || forward("") != 0)
    {
        return __LINE__;
    }
    // With stdout redirected to a file, the raw write precedes all the buffered stdio bytes.
    if (write(1, "raw:", 4) != 4 || fflush(__stdoutp) != 0)
    {
        return __LINE__;
    }
    GuestFile* const original = __stdoutp;
    __stdoutp = __stderrp;
    if (printf("err:%d", 1) != 5 || forward("+%d", 2) != 2 || putchar(':') != ':' ||
        puts("end") != '\n' || fflush(__stdoutp) != 0)
    {
        return __LINE__;
    }
    __stdoutp = original;
    return 0;
}

static int bad_write(int result)
{
    const int failed = result == -1 && *__error() == 9 && ferror(__stdoutp);
    clearerr(__stdoutp);
    *__error() = 0;
    return failed;
}

static int check_write_errors(void)
{
    GuestFile* const original = __stdoutp;
    __stdoutp = __stdinp;
    if (!bad_write(printf("bad")) || !bad_write(forward("bad")) || !bad_write(puts("bad")) ||
        !bad_write(putchar('!')))
    {
        return __LINE__;
    }
    __stdoutp = original;
    if (close(1) != 0 || printf("pending") != 7 || ferror(original) || !bad_write(fflush(original)))
    {
        return __LINE__;
    }
    return 0;
}

static int check_unsupported_format(void)
{
    int count = 37;
    *__error() = 0;
    if (printf("unexpected%n", &count) != -1 || *__error() != 22 || count != 37)
    {
        return __LINE__;
    }
    *__error() = 0;
    return forward("unexpected%n", &count) == -1 && *__error() == 22 && count == 37 ? 0 : __LINE__;
}

static int generated_calls(void)
{
    unsigned char row[6];
    while (fread(row, 1, sizeof(row), __stdinp) == sizeof(row))
    {
        const char text[] = {(char)row[3], (char)row[4], (char)row[5], '\0'};
        int result;
        switch (row[0])
        {
        case 0:
            result = printf("%+0*d", row[1], (int)row[2] - 128);
            break;
        case 1:
            result = forward("[%*.*s:%x]", row[1], row[2] % 4, text, (unsigned)row[5]);
            break;
        case 2:
            result = puts(text);
            break;
        case 3:
            result = putchar((int)row[4] - 256);
            break;
        case 4:
            result = fflush(__stdoutp);
            if (write(1, "|", 1) != 1)
            {
                return __LINE__;
            }
            break;
        default:
            return __LINE__;
        }
        if (write(2, &result, sizeof(result)) != sizeof(result))
        {
            return __LINE__;
        }
    }
    return ferror(__stdinp) || fflush(__stdoutp) != 0 ? __LINE__ : 0;
}

int main(int argc, char** argv)
{
    if (argc == 2)
    {
        if (argv[1][0] == 'e')
        {
            return printf("exit:%d", 73) == 7 ? 0 : __LINE__;
        }
        return argv[1][0] == 'g' ? generated_calls() : check_unsupported_format();
    }
    const int status = check_output();
    return status ? status : check_write_errors();
}
