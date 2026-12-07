// SPDX-License-Identifier: GPL-3.0-or-later
#include <unwind.h>

static unsigned cleanups;
static _Unwind_Reason_Code reason;
static _Unwind_Exception* deleted;

static void cleanup(_Unwind_Reason_Code why, _Unwind_Exception* header)
{
    ++cleanups;
    reason = why;
    deleted = header;
}

static __attribute__((noinline)) int catch_foreign(_Unwind_Exception* header)
{
    @try
    {
        (void)_Unwind_RaiseException(header);
        return 2;
    }
    @catch (...)
    {
        if (cleanups != 0)
        {
            return 3;
        }
    }
    return cleanups == 1 && reason == _URC_FOREIGN_EXCEPTION_CAUGHT && deleted == header ? 73 : 4;
}

int main(void)
{
    _Unwind_Exception header = {.exception_class = 0x4d41434354455354ULL,
                                .exception_cleanup = cleanup};
    int result = catch_foreign(&header);
    if (result != 73)
    {
        return result;
    }
    _Unwind_Exception uncaught = {.exception_class = header.exception_class,
                                  .exception_cleanup = cleanup};
    return _Unwind_RaiseException(&uncaught) == _URC_END_OF_STACK && cleanups == 1 ? 73 : 5;
}
