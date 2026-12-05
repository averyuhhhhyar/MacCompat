// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

    typedef const struct MaccompatCFAllocator* MaccompatCFAllocatorRef;
    typedef const struct MaccompatCFString* MaccompatCFStringRef;
    typedef signed long MaccompatCFIndex;
    typedef unsigned int MaccompatCFStringEncoding;

    enum
    {
        MACCOMPAT_CF_STRING_ENCODING_UTF8 = 0x08000100
    };

    // Supports the default allocator (null) and UTF-8 C strings up to 1 MiB.
    // Returns an owned, immutable string, or null for unsupported or invalid input.
    MaccompatCFStringRef logic_compat_cf_string_create_with_c_string(
        MaccompatCFAllocatorRef allocator, const char* string, MaccompatCFStringEncoding encoding);

    // Counts UTF-16 code units in a live string from this API.
    MaccompatCFIndex logic_compat_cf_string_get_length(MaccompatCFStringRef string);
    // Releases an owned reference to a supported, live CoreFoundation object.
    void logic_compat_cf_release(const void* object);

#ifdef __cplusplus
}
#endif
