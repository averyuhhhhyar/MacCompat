// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>

long wcstol(const wchar_t*, wchar_t**, int);
long long wcstoll(const wchar_t*, wchar_t**, int);
unsigned long wcstoul(const wchar_t*, wchar_t**, int);
unsigned long long wcstoull(const wchar_t*, wchar_t**, int);
int* __error(void);

_Static_assert(sizeof(wchar_t) == 4 && _Alignof(wchar_t) == 4 && (wchar_t)-1 < 0, "Intel wchar_t");
_Static_assert(sizeof(long) == 8 && sizeof(long long) == 8, "Intel LP64");

int main(void)
{
    const struct
    {
        const wchar_t* text;
        int base;
        ptrdiff_t consumed;
        long long signed_value;
        unsigned long long unsigned_value;
        int signed_errno;
        int unsigned_errno;
    } cases[] = {
        {L"\t\n\v\f\r -0XfF!", 0, 11, -255, -255ULL, 79, 79},
        {L"08", 0, 1, 0, 0, 79, 79},
        {L"0b101", 2, 1, 0, 0, 79, 79},
        {L"0x", 0, 0, 0, 0, 22, 22},
        {L" -0Xg", 16, 0, 0, 0, 22, 22},
        {L"zZ\u0131", 36, 2, 1295, 1295, 79, 79},
        {L"\u0131", 10, 0, 0, 0, 22, 22},
        {L"\u20031", 10, 0, 0, 0, 22, 22},
        {L"", 0, 0, 0, 0, 22, 22},
        {L"12", 37, 0, 0, 0, 22, 22},
        {L"9223372036854775807", 10, 19, __LONG_LONG_MAX__, __LONG_LONG_MAX__, 79, 79},
        {L"-9223372036854775808", 10, 20, -__LONG_LONG_MAX__ - 1, 1ULL << 63, 79, 79},
        {L"-9223372036854775809!", 10, 20, -__LONG_LONG_MAX__ - 1, __LONG_LONG_MAX__, 34, 79},
        {L"18446744073709551615", 10, 20, __LONG_LONG_MAX__, ~0ULL, 34, 79},
        {L"-18446744073709551615", 10, 21, -__LONG_LONG_MAX__ - 1, 1, 34, 79},
        {L"-184467440737095516160!", 10, 22, -__LONG_LONG_MAX__ - 1, ~0ULL, 34, 34},
    };
    int* const error = __error();
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        const wchar_t* text = cases[i].text;
        const wchar_t* expected_end = text + cases[i].consumed;
        wchar_t* end = NULL;
        *error = 79;
        if (wcstol(text, &end, cases[i].base) != cases[i].signed_value || end != expected_end ||
            *error != cases[i].signed_errno)
        {
            return 1;
        }
        *error = 79;
        end = NULL;
        if (wcstoll(text, &end, cases[i].base) != cases[i].signed_value || end != expected_end ||
            *error != cases[i].signed_errno)
        {
            return 2;
        }
        *error = 79;
        end = NULL;
        if (wcstoul(text, &end, cases[i].base) != cases[i].unsigned_value || end != expected_end ||
            *error != cases[i].unsigned_errno)
        {
            return 3;
        }
        *error = 79;
        end = NULL;
        if (wcstoull(text, &end, cases[i].base) != cases[i].unsigned_value || end != expected_end ||
            *error != cases[i].unsigned_errno)
        {
            return 4;
        }
    }
    *error = 79;
    if (wcstoll(L"+", NULL, 0) != 0 || *error != 22 ||
        wcstoull(L"10000000000000000", NULL, 16) != ~0ULL || *error != 34)
    {
        return 5;
    }
    return 73;
}
