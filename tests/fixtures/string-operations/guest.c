// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>

extern char* strcat(char*, const char*);
extern char* strncat(char*, const char*, size_t);
extern size_t strnlen(const char*, size_t);
extern size_t wcslen(const wchar_t*);
extern int memcmp(const void*, const void*, size_t);
extern int* __error(void);

_Static_assert(sizeof(size_t) == 8 && sizeof(void*) == 8, "Intel Darwin LP64");
_Static_assert(sizeof(wchar_t) == 4 && _Alignof(wchar_t) == 4 && (wchar_t)-1 < 0,
               "Intel Darwin wchar_t");

// The host driver also runs this guest with these three bytes against a guard page.
static const char bytes[3] = {'x', 'y', 'z'};
const char* bounded_input = bytes;

int main(void)
{
    int* const error = __error();
    *error = 77;
    char buf[] = {'!', 'A', '\0', '?', '?', '?', '?', '?'};
    char* const dst = buf + 1;
    if (strcat(dst, "B") != dst || memcmp(buf, "!AB\0????", sizeof(buf)) != 0)
    {
        return 1;
    }
    if (strncat(dst, bounded_input + 1, 2) != dst || memcmp(buf, "!AByz\0??", sizeof(buf)) != 0)
    {
        return 2;
    }
    if (strncat(dst, "unused", 0) != dst || memcmp(buf, "!AByz\0??", sizeof(buf)) != 0)
    {
        return 3;
    }
    if (strncat(dst, "C", 2) != dst || memcmp(buf, "!AByzC\0?", sizeof(buf)) != 0)
    {
        return 4;
    }
    if (strnlen(bounded_input, 3) != 3 || strnlen(bounded_input + 2, 0) != 0 ||
        strnlen("a\0b", 3) != 1)
    {
        return 5;
    }
    const wchar_t wide[] = {0x100, 0x10000, 0, 0x20};
    if (wcslen(wide) != 2 || wcslen(wide + 2) != 0)
    {
        return 6;
    }
    return *error == 77 ? 0 : 7;
}
