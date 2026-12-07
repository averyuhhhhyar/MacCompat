// SPDX-License-Identifier: GPL-3.0-or-later
// Expected strings follow Apple Libc-1439.141.1 as read from source, not a Mac.

extern int snprintf(char* buffer, unsigned long size, const char* format, ...);
extern int vsnprintf(char* buffer, unsigned long size, const char* format,
                     __builtin_va_list arguments);
extern int asprintf(char** result, const char* format, ...);
extern int vasprintf(char** result, const char* format, __builtin_va_list arguments);
extern void free(void* memory);
extern int* __error(void);

enum
{
    darwin_einval = 22,
    preserved_errno = 123
};

typedef union
{
    float value;
    unsigned bits;
} Single;

typedef union
{
    double value;
    unsigned long long bits;
} Double;

typedef union
{
    long double value;
    unsigned long long words[2];
} Extended;

// The host reads the j, z and t modifiers as these types.
_Static_assert(_Generic((__INTMAX_TYPE__)0, long: 1, default: 0) &&
                   _Generic((__UINTMAX_TYPE__)0, unsigned long: 1, default: 0) &&
                   _Generic((__SIZE_TYPE__)0, unsigned long: 1, default: 0) &&
                   _Generic((__PTRDIFF_TYPE__)0, long: 1, default: 0),
               "Intel Darwin length-modifier types");

static int matches(int count, const char* text, const char* expected)
{
    int length = 0;
    while (expected[length] && text[length] == expected[length])
    {
        ++length;
    }
    return count == length && !expected[length] && !text[length];
}

// The three calls below copy libc++abi's FloatLiteralImpl<Float>::printLeft:
// the same format, promoted argument and buffer size for each type.
static int float_literal(unsigned bits, const char* expected)
{
    const Single single = {.bits = bits};
    char num[24];
    return matches(snprintf(num, sizeof(num), "%af", single.value), num, expected);
}

static int double_literal(unsigned long long bits, const char* expected)
{
    const Double wide = {.bits = bits};
    char num[32];
    return matches(snprintf(num, sizeof(num), "%a", wide.value), num, expected);
}

static int long_double_literal(unsigned long long significand, unsigned sign_exponent,
                               const char* expected)
{
    const Extended extended = {.words = {significand, sign_exponent}};
    char num[42];
    return matches(snprintf(num, sizeof(num), "%LaL", extended.value), num, expected);
}

static int forward(char* buffer, unsigned long size, const char* format, ...)
{
    __builtin_va_list arguments;
    __builtin_va_start(arguments, format);
    const int count = vsnprintf(buffer, size, format, arguments);
    __builtin_va_end(arguments);
    return count;
}

static int forward_allocated(char** result, const char* format, ...)
{
    __builtin_va_list arguments;
    __builtin_va_start(arguments, format);
    const int count = vasprintf(result, format, arguments);
    __builtin_va_end(arguments);
    return count;
}

static int hexadecimal_literals(void)
{
    if (!float_literal(0x3f800000U, "0x1p+0f") || !float_literal(0x4048f5c3U, "0x1.91eb86p+1f") ||
        !float_literal(0x00000001U, "0x1p-149f") ||
        !float_literal(0x807fffffU, "-0x1.fffffcp-127f") ||
        !float_literal(0x00800000U, "0x1p-126f") ||
        !float_literal(0xff7fffffU, "-0x1.fffffep+127f") ||
        !float_literal(0x00000000U, "0x0p+0f") || !float_literal(0x80000000U, "-0x0p+0f") ||
        !float_literal(0x7f800000U, "inff") || !float_literal(0xff800000U, "-inff") ||
        !float_literal(0x7fc00000U, "nanf") || !float_literal(0xffc00000U, "nanf"))
    {
        return __LINE__;
    }
    if (!double_literal(0x3ff0000000000000ULL, "0x1p+0") ||
        !double_literal(0x3fb999999999999aULL, "0x1.999999999999ap-4") ||
        !double_literal(0x0000000000000001ULL, "0x1p-1074") ||
        !double_literal(0x800fffffffffffffULL, "-0x1.ffffffffffffep-1023") ||
        !double_literal(0x0000000000000003ULL, "0x1.8p-1073") ||
        !double_literal(0x0010000000000000ULL, "0x1p-1022") ||
        !double_literal(0xffefffffffffffffULL, "-0x1.fffffffffffffp+1023") ||
        !double_literal(0x0000000000000000ULL, "0x0p+0") ||
        !double_literal(0x8000000000000000ULL, "-0x0p+0") ||
        !double_literal(0x7ff0000000000000ULL, "inf") ||
        !double_literal(0xfff0000000000000ULL, "-inf") ||
        !double_literal(0x7ff8000000000000ULL, "nan") ||
        !double_literal(0xfff8000000000000ULL, "nan"))
    {
        return __LINE__;
    }
    if (!long_double_literal(0x8000000000000000ULL, 0x3fff, "0x8p-3L") ||
        !long_double_literal(0xcccccccccccccccdULL, 0x3ffb, "0xc.ccccccccccccccdp-7L") ||
        !long_double_literal(0x0000000000000001ULL, 0x0000, "0x8p-16448L") ||
        !long_double_literal(0x7fffffffffffffffULL, 0x8000, "-0xf.ffffffffffffffep-16386L") ||
        !long_double_literal(0x0000000000abcdefULL, 0x0000, "0xa.bcdefp-16425L") ||
        !long_double_literal(0x8000000000000000ULL, 0x0001, "0x8p-16385L") ||
        !long_double_literal(0xffffffffffffffffULL, 0xfffe, "-0xf.fffffffffffffffp+16380L") ||
        !long_double_literal(0x0000000000000000ULL, 0x0000, "0x0p+0L") ||
        !long_double_literal(0x0000000000000000ULL, 0x8000, "-0x0p+0L") ||
        !long_double_literal(0x8000000000000000ULL, 0x7fff, "infL") ||
        !long_double_literal(0x8000000000000000ULL, 0xffff, "-infL") ||
        !long_double_literal(0xc000000000000000ULL, 0x7fff, "nanL") ||
        !long_double_literal(0xc000000000000000ULL, 0xffff, "nanL"))
    {
        return __LINE__;
    }
    return 0;
}

static int bounded(void)
{
    char buffer[96];
    if (!matches(snprintf(buffer, sizeof(buffer), "%s:%d: %s|%5.2s|%-4c|%p|%#llx|%zu", "file", -12,
                          (const char*)0, "abc", 'x', (void*)0, 255ULL, sizeof(buffer)),
                 buffer, "file:-12: (null)|   ab|x   |0x0|0xff|96") ||
        !matches(snprintf(buffer, sizeof(buffer), "Unknown error %d %f %.0Lf %Lf %e", 99, 1.5, 2.5L,
                          -0.25L, 12345.678),
                 buffer, "Unknown error 99 1.500000 2 -0.250000 1.234568e+04"))
    {
        return __LINE__;
    }
    // Each length modifier with the Darwin type it names; most are passed on the stack.
    if (!matches(snprintf(buffer, sizeof(buffer), "%ld %lld %jd %zd %td|%lu %llu %ju %zu %tx", -1L,
                          -2LL, (__INTMAX_TYPE__)-3, (long)-4, (__PTRDIFF_TYPE__)-5, 1UL, 2ULL,
                          (__UINTMAX_TYPE__)3, (__SIZE_TYPE__)4, (unsigned __PTRDIFF_TYPE__)14),
                 buffer, "-1 -2 -3 -4 -5|1 2 3 4 e"))
    {
        return __LINE__;
    }
    buffer[5] = buffer[6] = '#';
    if (snprintf(buffer, 6, "%d-%s", 123, "truncated") != 13 || !matches(5, buffer, "123-t") ||
        buffer[6] != '#' || snprintf((char*)0, 0, "%d-%s", 123, "truncated") != 13 ||
        snprintf(buffer, 0, "%d", 7) != 1 || buffer[0] != '1')
    {
        return __LINE__;
    }
    // Seven integers and nine doubles overflow the registers; the long doubles are stack-only.
    const Extended smallest = {.words = {1, 0}};
    const char* const mixed = "%d %ld %u %d %d %d %d|%f %f %f %f %f %f %f %f %.1f|%La %Lf %s";
    const char* const expected = "1 2 3 4 5 6 7|1.000000 2.000000 3.000000 4.000000 5.000000 "
                                 "6.000000 7.000000 8.000000 9.5|0x8p-16448 2.500000 end";
    char wide[160];
    const int measured = forward((char*)0, 0, mixed, 1, 2L, 3U, 4, 5, 6, 7, 1.0, 2.0, 3.0, 4.0, 5.0,
                                 6.0, 7.0, 8.0, 9.5, smallest.value, 2.5L, "end");
    if (measured <= 0 || (unsigned long)measured >= sizeof(wide) ||
        !matches(forward(wide, (unsigned long)measured + 1, mixed, 1, 2L, 3U, 4, 5, 6, 7, 1.0, 2.0,
                         3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.5, smallest.value, 2.5L, "end"),
                 wide, expected) ||
        *__error() != preserved_errno)
    {
        return __LINE__;
    }
    int untouched = 37;
    buffer[1] = '#';
    if (snprintf(buffer, sizeof(buffer), "%d %g", 1, 2.0) != -1 || *__error() != darwin_einval ||
        buffer[0] || buffer[1] != '#')
    {
        return __LINE__;
    }
    *__error() = preserved_errno;
    if (forward(buffer, sizeof(buffer), "%.3a%n", 1.0, &untouched) != -1 ||
        *__error() != darwin_einval || buffer[0] || untouched != 37)
    {
        return __LINE__;
    }
    *__error() = preserved_errno;
    return 0;
}

static int allocated(void)
{
    char* name = 0;
    const int name_length =
        asprintf(&name, "$SwiftEmergencyPlaceholderClassName%016lx", 0x7ff812345678UL);
    if (!name || !matches(name_length, name, "$SwiftEmergencyPlaceholderClassName00007ff812345678"))
    {
        return __LINE__;
    }
    free(name);
    char* message = 0;
    const int message_length =
        forward_allocated(&message, "terminating due to %s exception of type %s: %s", "uncaught",
                          "std::runtime_error", "what");
    if (!message ||
        !matches(message_length, message,
                 "terminating due to uncaught exception of type std::runtime_error: what"))
    {
        return __LINE__;
    }
    free(message);
    // Longer than Libc's initial 128-byte allocation.
    char* padded = 0;
    if (asprintf(&padded, "%-300s|%0300d", "left", 7) != 601 || !padded || padded[0] != 'l' ||
        padded[299] != ' ' || padded[300] != '|' || padded[301] != '0' || padded[600] != '7' ||
        padded[601] || *__error() != preserved_errno)
    {
        return __LINE__;
    }
    free(padded);
    char* rejected = (char*)&name;
    if (asprintf(&rejected, "%s %g", "unsupported", 1.0) != -1 || rejected ||
        *__error() != darwin_einval)
    {
        return __LINE__;
    }
    return 0;
}

int main(void)
{
    *__error() = preserved_errno;
    int line = hexadecimal_literals();
    line = line ? line : bounded();
    return line ? line : allocated();
}
