// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

struct MaccompatObjcWeakProvider
{
    MaccompatObject (*store)(MaccompatObject*, MaccompatObject);
    MaccompatObject (*initialize)(MaccompatObject*, MaccompatObject);
    void (*destroy)(MaccompatObject*);
    MaccompatObject (*load_retained)(MaccompatObject*);
};

#ifdef __cplusplus
namespace logic_compat
{
inline constexpr MaccompatObjcWeakProvider objc_weak_provider{
    logic_compat_objc_store_weak, logic_compat_objc_init_weak, logic_compat_objc_destroy_weak,
    logic_compat_objc_load_weak_retained};
}
#endif
