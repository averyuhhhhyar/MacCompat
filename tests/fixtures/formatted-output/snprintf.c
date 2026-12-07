// SPDX-License-Identifier: GPL-3.0-or-later
typedef __SIZE_TYPE__ size_type;
extern int snprintf(char*, size_type, const char*, ...);

_Static_assert(__LDBL_MANT_DIG__ == 64 && sizeof(long double) == 16, "Intel x87 long double");

static int float_literal(char* out, size_type size)
{
    return snprintf(out, size, "%af", -0x1.fffffep+127f);
}

static int double_literal(char* out, size_type size)
{
    return snprintf(out, size, "%a", 0x1p-1074);
}

static int extended_literal(char* out, size_type size)
{
    return snprintf(out, size, "%LaL", 0x1.0000000000000002p+0L);
}

static int mixed(char* out, size_type size)
{
    return snprintf(out, size, "%d%d%d%d|%a%a%a%a%a%a%a%a%a|%La:%d", 1, 2, 3, 4, 1., 2., 3., 4., 5.,
                    6., 7., 8., 9., 1.5L, 5);
}

static int check(int (*format)(char*, size_type), const char* expected, size_type capacity)
{
    int length = 0;
    while (expected[length])
    {
        ++length;
    }
    if (format((char*)0, 0) != length)
    {
        return 0;
    }
    for (size_type size = 0; size <= capacity; ++size)
    {
        char bytes[128];
        for (size_type i = 0; i < sizeof(bytes); ++i)
        {
            bytes[i] = '#';
        }
        if (format(bytes + 1, size) != length || bytes[0] != '#')
        {
            return 0;
        }
        size_type i = 0;
        if (size)
        {
            while (i + 1 < size && expected[i])
            {
                if (bytes[1 + i] != expected[i])
                {
                    return 0;
                }
                ++i;
            }
            if (bytes[1 + i++] != '\0')
            {
                return 0;
            }
        }
        for (; 1 + i < sizeof(bytes); ++i)
        {
            if (bytes[1 + i] != '#')
            {
                return 0;
            }
        }
    }
    return 1;
}

int main(void)
{
    // libc++abi's three demangler call sites use 24, 32 and 42 bytes respectively.
    if (!check(float_literal, "-0x1.fffffep+127f", 24))
        return 11;
    if (!check(double_literal, "0x1p-1074", 32))
        return 12;
    if (!check(extended_literal, "0x8.000000000000001p-3L", 42))
        return 13;
    if (!check(mixed,
               "1234|0x1p+00x1p+10x1.8p+10x1p+20x1.4p+20x1.8p+20x1.cp+20x1p+30x1.2p+3|0xcp-3:5",
               96))
        return 14;
    return 73;
}
