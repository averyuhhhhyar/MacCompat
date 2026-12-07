// SPDX-License-Identifier: GPL-3.0-or-later
#include <unwind.h>

__attribute__((objc_exception))
@interface NSException
@end

static _Unwind_Exception exception;
static unsigned matched, cleaned;

static void cleanup(_Unwind_Reason_Code reason, _Unwind_Exception* header)
{
    if (reason == _URC_FOREIGN_EXCEPTION_CAUGHT && header == &exception)
    {
        ++cleaned;
    }
}

static void raise_foreign(void)
{
    @try
    {
        (void)_Unwind_RaiseException(&exception);
    }
    @catch (NSException* ignored)
    {
        (void)ignored;
        ++matched;
    }
}

int check_foreign(void)
{
    exception.exception_class = 0x4d41434354455354ULL;
    exception.exception_cleanup = cleanup;
    @try
    {
        raise_foreign();
        return 0;
    }
    @catch (...)
    {
    }
    return matched == 0 && cleaned == 1;
}
