// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct _xlocale* locale_t;
extern int ___mb_cur_max_l(locale_t);
extern int ___tolower_l(int, locale_t);
extern int ___toupper_l(int, locale_t);
extern locale_t newlocale(int, const char*, locale_t);
extern int freelocale(locale_t);
extern int* __error(void);

static int check_c_locale(locale_t locale)
{
    *__error() = 71;
    if (___mb_cur_max_l(locale) != 1)
        return 0;
    for (int c = 0; c <= 256; ++c)
    {
        const int lower = c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
        const int upper = c >= 'a' && c <= 'z' ? c - ('a' - 'A') : c;
        if (___tolower_l(c, locale) != lower || ___toupper_l(c, locale) != upper)
            return 0;
    }
    const int outside[] = {-1, -__INT_MAX__ - 1, 0x10428, __INT_MAX__};
    for (unsigned i = 0; i < sizeof(outside) / sizeof(*outside); ++i)
        if (___tolower_l(outside[i], locale) != outside[i] ||
            ___toupper_l(outside[i], locale) != outside[i])
            return 0;
    return *__error() == 71;
}

int main(void)
{
    locale_t global = (locale_t)-1L;
    locale_t unknown = (locale_t)-2L;
    locale_t c = newlocale(0x3f, "C", 0);
    locale_t copy = newlocale(2, "POSIX", c);
    if (!c || !copy || c == copy || !check_c_locale(0) || !check_c_locale(global) ||
        !check_c_locale(c) || freelocale(c) != 0 || !check_c_locale(copy))
        return 10;

    *__error() = 0;
    if (___mb_cur_max_l(c) != 0 || *__error() != 22)
        return 11;
    *__error() = 0;
    if (___toupper_l('a', c) != -1 || *__error() != 22)
        return 12;
    *__error() = 0;
    if (___tolower_l(0x100, unknown) != -1 || *__error() != 22)
        return 13;
    *__error() = 0;
    if (___tolower_l(-2, unknown) != -2 || ___toupper_l(-1, c) != -1 || *__error())
        return 14;
    if (freelocale(global) != -1 || *__error() != 22 || freelocale(0) != -1 ||
        freelocale(c) != -1 || freelocale(copy) != 0)
        return 15;
    *__error() = 0;
    if (newlocale(2, "en_US.UTF-8", 0) || *__error() != 22 || newlocale(0x40, "C", global) ||
        newlocale(2, "C", unknown) || newlocale(2, "", 0))
        return 16;
    return 73;
}
