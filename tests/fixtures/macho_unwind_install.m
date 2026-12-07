// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdint.h>
#include <unwind.h>

extern int raise_to_landing_pad(_Unwind_Exception*);

static _Unwind_Exception exception;
static unsigned installs, cleanups;
static int deleted_expected_header;
static int wrong_selector;

void install_context(struct _Unwind_Context* context, _Unwind_Exception* header, uintptr_t selector,
                     uintptr_t landing_pad)
{
    ++installs;
    _Unwind_SetGR(context, __builtin_eh_return_data_regno(0), (uintptr_t)header);
    _Unwind_SetGR(context, __builtin_eh_return_data_regno(1), selector + wrong_selector);
    _Unwind_SetIP(context, landing_pad);
}

static void cleanup(_Unwind_Reason_Code reason, _Unwind_Exception* header)
{
    ++cleanups;
    deleted_expected_header = reason == _URC_FOREIGN_EXCEPTION_CAUGHT && header == &exception;
}

int check_landing_pad(_Unwind_Exception* header, uintptr_t selector)
{
    if (header != &exception || installs != 1 || cleanups != 0)
    {
        return 3;
    }
    _Unwind_DeleteException(header);
    if (cleanups != 1 || !deleted_expected_header)
    {
        return 4;
    }
    switch (selector)
    {
    case 1:
        return 73;
    case 2:
        return 74;
    default:
        return 5;
    }
}

int main(int argc, char** argv)
{
    (void)argv;
    wrong_selector = argc == 2;
    exception.exception_class = 0x4d41434354455354ULL;
    exception.exception_cleanup = cleanup;
    return raise_to_landing_pad(&exception);
}
