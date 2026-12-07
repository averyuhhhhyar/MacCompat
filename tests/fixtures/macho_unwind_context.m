// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdint.h>

struct _Unwind_Context;
extern uintptr_t _Unwind_GetIP(struct _Unwind_Context*);
extern uintptr_t _Unwind_GetRegionStart(struct _Unwind_Context*);
extern uintptr_t _Unwind_GetLanguageSpecificData(struct _Unwind_Context*);
extern int capture_caller(int (*check)(struct _Unwind_Context*, uintptr_t));
extern const unsigned char guest_lsda[] __asm("section$start$__TEXT$__gcc_except_tab");

static int check_frame(struct _Unwind_Context* context, uintptr_t return_address);

__attribute__((noinline)) static int query_frame(void)
{
    @try
    {
        return capture_caller(check_frame);
    }
    @catch (...)
    {
        return 2;
    }
}

static int check_frame(struct _Unwind_Context* context, uintptr_t return_address)
{
    if (_Unwind_GetIP(context) != return_address ||
        _Unwind_GetRegionStart(context) != (uintptr_t)&query_frame)
    {
        return 3;
    }
    const unsigned char* table = (const unsigned char*)_Unwind_GetLanguageSpecificData(context);
    // This image has one small catch-all table with a one-byte offset to the type table end.
    if (!table || guest_lsda[0] != 0xff || guest_lsda[1] != 0x9b || guest_lsda[2] >= 128)
    {
        return 4;
    }
    for (unsigned i = 0; i < 3u + guest_lsda[2]; ++i)
    {
        if (table[i] != guest_lsda[i])
        {
            return 5;
        }
    }
    return 73;
}

int main(void)
{
    return query_frame();
}
