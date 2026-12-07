// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

#ifdef TLV_DYLIB
#define IMAGE_ACCESS library_access
enum
{
    initial_value = 1729
};
#else
#define IMAGE_ACCESS app_access
enum
{
    initial_value = 2467
};
#endif

// Hidden so the separate assembly probe can use the compiler's real descriptor.
__attribute__((visibility("hidden"))) _Alignas(tlv_alignment) _Thread_local int initialized =
    initial_value;
static _Alignas(tlv_alignment) _Thread_local unsigned char zero_fill[19];
static int pointer_target;
static _Thread_local int* volatile template_pointer = &pointer_target;

extern int* probe_registers(void);

int IMAGE_ACCESS(int before, int after, struct TlvAddresses* addresses)
{
    int* first = probe_registers();
    if (!first)
    {
        return 1;
    }
    if (probe_registers() != first || first != &initialized)
    {
        return 2;
    }
    if (*first != (before ? before : initial_value))
    {
        return 3;
    }
    if (zero_fill[0] != before || zero_fill[sizeof(zero_fill) - 1] != before)
    {
        return 4;
    }
    if (template_pointer != (before ? first : &pointer_target))
    {
        return 5;
    }
    addresses->initialized = first;
    addresses->zero_fill = zero_fill;
    if (before != after)
    {
        *first = after;
        zero_fill[0] = zero_fill[sizeof(zero_fill) - 1] = (unsigned char)after;
        template_pointer = first;
    }
    return 0;
}
