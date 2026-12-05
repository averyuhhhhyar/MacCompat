// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

struct MaccompatObjcPoolProvider
{
    void* (*push)(void);
    void (*pop)(void*);
    MaccompatObject (*autorelease)(MaccompatObject);
};

#ifdef __cplusplus
namespace logic_compat
{
inline constexpr MaccompatObjcPoolProvider objc_pool_provider{
    logic_compat_objc_pool_push, logic_compat_objc_pool_pop, logic_compat_objc_autorelease};
}
#endif
