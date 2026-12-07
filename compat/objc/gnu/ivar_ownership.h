// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "../ivar_ownership.h"

struct objc_ivar;
#ifdef __cplusplus
extern "C"
{
#endif
    void logic_objc_set_ivar_ownership(struct objc_ivar* ivar, enum logic_ivar_ownership ownership);
    int logic_objc_ivar_has_ownership(struct objc_ivar* ivar);
#ifdef __cplusplus
}
#endif
