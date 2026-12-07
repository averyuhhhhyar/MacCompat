// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct _xlocale* locale_t;
locale_t newlocale(int, const char*, locale_t);
int freelocale(locale_t);
float strtof_l(const char*, char**, locale_t);
double strtod_l(const char*, char**, locale_t);
long double strtold_l(const char*, char**, locale_t);
unsigned short __truncsfhf2(float);
int* __error(void);

_Static_assert(sizeof(long double) == 16 && _Alignof(long double) == 16 && __LDBL_MANT_DIG__ == 64,
               "Intel extended precision");

int main(void)
{
    const char half[] = "1.0009765625!";
    char* end;
    int* const error = __error();
    *error = 0;
    const float single = strtof_l(half, &end, 0);
    if (end != half + 12 || single != 1.0009765625f || __truncsfhf2(single) != 0x3c01 ||
        *error != 0)
    {
        return 1;
    }

    const char extended[] = "0x1.0000000000000002p+4096?";
    volatile long double wide = strtold_l(extended, &end, 0);
    if (wide != 0x1.0000000000000002p+4096L || end != extended + sizeof(extended) - 2 ||
        *error != 0)
    {
        return 2;
    }

    locale_t locale = newlocale(0x3f, "C", 0);
    locale_t copy = newlocale(0x10, "POSIX", locale);
    if (!locale || !copy || copy == locale || freelocale(locale) != 0 || *error != 0)
    {
        return 3;
    }
    const char decimal[] = " \t-1.0000000000000002e0,";
    if (strtod_l(decimal, &end, copy) != -0x1.0000000000001p0 ||
        end != decimal + sizeof(decimal) - 2 || *error != 0)
    {
        return 4;
    }
    const char overflow[] = "-1e99999/";
    if (strtod_l(overflow, &end, copy) != -__builtin_inf() || end != overflow + 8 || *error != 34)
    {
        return 5;
    }
    const char invalid[] = "\xc2\xa0+1";
    if (strtof_l(invalid, &end, (locale_t)-1) != 0 || end != invalid || *error != 34 ||
        freelocale(copy) != 0)
    {
        return 6;
    }
    if (strtold_l(extended, &end, copy) != 0 || end != extended || *error != 22 ||
        freelocale(copy) != -1 || newlocale(0x3f, "fr_FR", 0))
    {
        return 7;
    }
    return 73;
}
