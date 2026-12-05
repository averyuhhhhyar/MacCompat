// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

#define MACCOMPAT_FIXTURE_OBJC_VALUE 0x0123456789abcdefUL
#define MACCOMPAT_FIXTURE_OBJC_CLASS_VALUE 0xfedcba9876543210UL
#define MACCOMPAT_FIXTURE_INHERITED_VALUE 0x5678UL
#define MACCOMPAT_FIXTURE_OVERRIDE_VALUE 0x1234UL

struct MaccompatObjcFixtureBridge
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

struct MaccompatObjcFixtureResult
{
    MaccompatObjcWord value;
    int signature_rejected;
    int missing_rejected;
};
