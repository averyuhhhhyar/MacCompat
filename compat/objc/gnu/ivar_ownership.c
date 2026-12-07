// SPDX-License-Identifier: GPL-3.0-or-later
#include "ivar_ownership.h"

#include <objc/runtime.h>

// The private metadata header requires Ivar from the public runtime header.
#include <ivar.h>

void logic_objc_set_ivar_ownership(Ivar ivar, enum logic_ivar_ownership ownership)
{
    switch (ownership)
    {
    case logic_ivar_strong:
        ivarSetOwnership(ivar, ownership_strong);
        break;
    case logic_ivar_weak:
    case logic_ivar_unsafe:
        ivarSetOwnership(ivar, ownership == logic_ivar_weak ? ownership_weak : ownership_unsafe);
        break;
    case logic_ivar_unqualified:
        return;
    }
    ivar->flags |= ivar_maccompat_kvc;
}

int logic_objc_ivar_has_ownership(Ivar ivar)
{
    return ivarGetOwnership(ivar) != ownership_invalid;
}
