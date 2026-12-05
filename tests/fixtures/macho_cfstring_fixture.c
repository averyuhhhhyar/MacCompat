// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/corefoundation/string.h>

extern MaccompatCFStringRef CFStringCreateWithCString(MaccompatCFAllocatorRef, const char*,
                                                      MaccompatCFStringEncoding);
extern MaccompatCFIndex CFStringGetLength(MaccompatCFStringRef);
extern void CFRelease(const void*);

MaccompatCFIndex maccompat_fixture_cf_length;
MaccompatCFIndex maccompat_fixture_cf_empty_length;

int maccompat_fixture_cf_run(void)
{
    // A, é, and U+1F642: 7 UTF-8 bytes, 3 scalars, 4 UTF-16 code units.
    static const char mixed[] = "A\xc3\xa9\xf0\x9f\x99\x82";
    static const char* const invalid[] = {"\xc0\x80",         "\xe0\x80\x80", "\xed\xa0\x80",
                                          "\xf4\x90\x80\x80", "\xf0\x9f",     "\xe2X\xac"};
    const MaccompatCFStringRef string =
        CFStringCreateWithCString(0, mixed, MACCOMPAT_CF_STRING_ENCODING_UTF8);
    if (!string)
    {
        return 0;
    }
    maccompat_fixture_cf_length = CFStringGetLength(string);
    CFRelease(string);
    const MaccompatCFStringRef empty =
        CFStringCreateWithCString(0, "", MACCOMPAT_CF_STRING_ENCODING_UTF8);
    if (!empty)
    {
        return 0;
    }
    maccompat_fixture_cf_empty_length = CFStringGetLength(empty);
    CFRelease(empty);
    for (unsigned index = 0; index < sizeof(invalid) / sizeof(invalid[0]); ++index)
    {
        const MaccompatCFStringRef rejected =
            CFStringCreateWithCString(0, invalid[index], MACCOMPAT_CF_STRING_ENCODING_UTF8);
        if (rejected)
        {
            CFRelease(rejected);
            return 0;
        }
    }
    const MaccompatCFStringRef unsupported = CFStringCreateWithCString(0, mixed, 0);
    if (unsupported)
    {
        CFRelease(unsupported);
        return 0;
    }
    return 1;
}
