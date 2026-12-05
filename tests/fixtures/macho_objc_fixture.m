// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_objc_fixture.h"

extern MaccompatClass objc_allocateClassPair(MaccompatClass, const char*, size_t);
extern void objc_registerClassPair(MaccompatClass);
extern id objc_getClass(const char*);
extern MaccompatSelector sel_registerName(const char*);
extern signed char class_addMethod(MaccompatClass, MaccompatSelector, MaccompatObjcImp,
                                   const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);
extern void objc_disposeClassPair(MaccompatClass);
extern signed char maccompat_fixture_try_send(MaccompatObject, MaccompatSelector,
                                              MaccompatObjcWord*);
extern MaccompatObjcWord send_word(id receiver, SEL selector) __asm__("_objc_msgSend");

struct MaccompatObjcFixtureResult maccompat_fixture_objc_result;
static MaccompatObject expected_self;
static MaccompatSelector expected_cmd;

static MaccompatObjcWord fixture_answer(MaccompatObject self, MaccompatSelector command)
{
    return self == expected_self && command == expected_cmd ? MACCOMPAT_FIXTURE_OBJC_VALUE : 0;
}

int maccompat_fixture_objc_run(void)
{
    static const char name[] = "MaccompatFixtureRoot";
    const MaccompatClass cls = objc_allocateClassPair(NULL, name, 0);
    const MaccompatSelector selector = sel_registerName("answer");
    const MaccompatSelector missing = sel_registerName("missing");
    if (!cls || !selector || !missing || objc_getClass(name) ||
        selector != sel_registerName("answer") || selector == missing ||
        @encode(MaccompatObjcWord)[0] != 'Q')
    {
        return 0;
    }
    const MaccompatObjcImp method = (MaccompatObjcImp)fixture_answer;
    maccompat_fixture_objc_result.signature_rejected =
        !class_addMethod(cls, missing, method, "d16@0:8");
    if (!class_addMethod(cls, selector, method, "Q16@0:8"))
    {
        return 0;
    }
    objc_registerClassPair(cls);
    if (objc_getClass(name) != (id)cls)
    {
        return 0;
    }
    expected_self = class_createInstance(cls, 0);
    expected_cmd = selector;
    if (!expected_self)
    {
        return 0;
    }
    maccompat_fixture_objc_result.value = send_word((id)expected_self, (SEL)selector);
    MaccompatObjcWord untouched = 123;
    maccompat_fixture_objc_result.missing_rejected =
        !maccompat_fixture_try_send(expected_self, missing, &untouched) && untouched == 123;
    expected_self = object_dispose(expected_self);
    objc_disposeClassPair(cls);
    return !expected_self && !objc_getClass(name);
}
