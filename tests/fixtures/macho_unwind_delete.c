// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>
#include <unwind.h>

_Static_assert(sizeof(_Unwind_Exception) == 32 && _Alignof(_Unwind_Exception) == 16,
               "Intel exception header");
_Static_assert(offsetof(_Unwind_Exception, exception_cleanup) == 8, "Intel cleanup slot");

static unsigned calls;
static _Unwind_Reason_Code received_reason;
static _Unwind_Exception* received_header;

static void cleanup(_Unwind_Reason_Code reason, _Unwind_Exception* header)
{
    ++calls;
    received_reason = reason;
    received_header = header;
}

int main(void)
{
    _Unwind_Exception header = {.exception_class = 0x4d41434354455354ULL,
                                .exception_cleanup = cleanup,
                                .private_1 = 0x12345678,
                                .private_2 = 0x87654321};
    _Unwind_DeleteException(&header);
    if (calls != 1 || received_reason != 1 || received_header != &header)
    {
        return 21;
    }
    if (header.exception_cleanup != cleanup)
    {
        return 22;
    }
    header.exception_cleanup = NULL;
    _Unwind_DeleteException(&header);
    return calls == 1 && header.exception_class == 0x4d41434354455354ULL &&
                   header.private_1 == 0x12345678 && header.private_2 == 0x87654321
               ? 73
               : 23;
}
