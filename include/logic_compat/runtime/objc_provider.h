// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

struct MaccompatObjcProvider
{
    MaccompatClass (*allocate)(MaccompatClass, const char*, size_t);
    void (*register_class)(MaccompatClass);
    MaccompatClass (*get_class)(const char*);
    MaccompatSelector (*selector)(const char*);
    signed char (*add_method)(MaccompatClass, MaccompatSelector, MaccompatObjcImp, const char*);
    MaccompatObject (*create_instance)(MaccompatClass, size_t);
    MaccompatObject (*dispose_object)(MaccompatObject);
    void (*dispose_class)(MaccompatClass);
    signed char (*try_send_word)(MaccompatObject, MaccompatSelector, MaccompatObjcWord*);
    MaccompatObjcImp (*lookup_imp)(MaccompatObject, MaccompatSelector);
};

#ifdef __cplusplus
namespace logic_compat
{

inline constexpr MaccompatObjcProvider objc_provider{
    logic_compat_objc_allocate,       logic_compat_objc_register,
    logic_compat_objc_get_class,      logic_compat_objc_selector,
    logic_compat_objc_add_method,     logic_compat_objc_create_instance,
    logic_compat_objc_dispose_object, logic_compat_objc_dispose_class,
    logic_compat_objc_try_send_word,  logic_compat_objc_lookup_imp};

}
#endif
