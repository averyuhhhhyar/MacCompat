// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_cfstring_fixture.h"

struct MaccompatCFStringBridge maccompat_fixture_host_cfstring;

MaccompatCFStringRef CFStringCreateWithCString(MaccompatCFAllocatorRef allocator, const char* text,
                                               MaccompatCFStringEncoding encoding)
{
    return maccompat_fixture_host_cfstring.create(allocator, text, encoding);
}

MaccompatCFIndex CFStringGetLength(MaccompatCFStringRef string)
{
    return maccompat_fixture_host_cfstring.length(string);
}

void CFRelease(const void* string)
{
    maccompat_fixture_host_cfstring.release(string);
}
