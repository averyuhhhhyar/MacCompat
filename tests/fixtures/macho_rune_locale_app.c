// SPDX-License-Identifier: GPL-3.0-or-later
// Intel byte layout, independent of host locale headers and the provider's declaration.
struct rune_locale
{
    char magic[8];
    char encoding[32];
    unsigned long rune_callbacks[2];
    int invalid_rune;
    unsigned properties[256];
    int lowercase[256];
    int uppercase[256];
    unsigned char tail[0x4c]; // Includes alignment padding before the extended ranges.
};

_Static_assert(__builtin_offsetof(struct rune_locale, properties) == 0x3c, "Intel rune properties");
_Static_assert(__builtin_offsetof(struct rune_locale, tail) == 0xc3c, "end of Intel cached tables");
_Static_assert(sizeof(struct rune_locale) == 0xc88, "Intel _RuneLocale size");

extern const struct rune_locale _DefaultRuneLocale;
extern long write(int, const void*, unsigned long);

int main(void)
{
    const struct rune_locale* locale = &_DefaultRuneLocale;
    if (__builtin_memcmp(locale->magic, "RuneMagA", sizeof(locale->magic)) ||
        __builtin_memcmp(locale->encoding, "NONE", sizeof("NONE")) || locale->rune_callbacks[0] ||
        locale->rune_callbacks[1] || locale->invalid_rune != 0xfffd)
    {
        return 10;
    }

    const unsigned digit = 0x400;
    const unsigned hex_digit = 0x10000;
    for (unsigned c = 0; c < 256; ++c)
    {
        const int decimal = c >= '0' && c <= '9';
        if (((locale->properties[c] & digit) != 0) != decimal ||
            (decimal && (locale->properties[c] & 0xff) != c - '0'))
        {
            return 11;
        }
    }
    if (!(locale->properties['F'] & hex_digit) || (locale->properties['F'] & 0xff) != 15 ||
        (locale->properties['G'] & hex_digit) || locale->properties[0xff] != 0)
    {
        return 12;
    }
    if (locale->lowercase['A'] != 'a' || locale->lowercase['z'] != 'z' ||
        locale->uppercase['z'] != 'Z' || locale->uppercase['A'] != 'A' ||
        locale->lowercase[0xff] != 0xff || locale->uppercase[0x80] != 0x80)
    {
        return 13;
    }
    for (unsigned i = 0; i < sizeof(locale->tail); ++i)
    {
        if (locale->tail[i] != 0)
        {
            return 14;
        }
    }
    return write(9, locale, sizeof(*locale)) == sizeof(*locale) ? 0 : 15;
}
