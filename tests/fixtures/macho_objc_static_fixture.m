// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_objc_fixture.h"

extern id objc_getClass(const char*);
extern MaccompatSelector sel_registerName(const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);

#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
static id expected_receiver;
#endif

__attribute__((objc_root_class))
@interface MaccompatStaticRoot
- (MaccompatObjcWord)answer;
+ (MaccompatObjcWord)answer;
@end

@implementation MaccompatStaticRoot
- (MaccompatObjcWord)answer
{
#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
    if (expected_receiver && self != expected_receiver)
    {
        return 0;
    }
#endif
    return self && _cmd == (SEL)sel_registerName("answer") ? MACCOMPAT_FIXTURE_OBJC_VALUE : 0;
}
+ (MaccompatObjcWord)answer
{
    if (_cmd != (SEL)sel_registerName("answer"))
    {
        return 0;
    }
    if (self == objc_getClass("MaccompatStaticChild"))
    {
        return MACCOMPAT_FIXTURE_INHERITED_VALUE;
    }
    return self == objc_getClass("MaccompatStaticRoot") ? MACCOMPAT_FIXTURE_OBJC_CLASS_VALUE : 0;
}
@end

@interface MaccompatStaticChild : MaccompatStaticRoot
- (MaccompatObjcWord)answer;
@end

@implementation MaccompatStaticChild
- (MaccompatObjcWord)answer
{
#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
    if ([super answer] != MACCOMPAT_FIXTURE_OBJC_VALUE)
    {
        return 0;
    }
#endif
    return self && _cmd == (SEL)sel_registerName("answer") ? MACCOMPAT_FIXTURE_OVERRIDE_VALUE : 0;
}
#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
+ (MaccompatObjcWord)answer
{
    return [super answer];
}
#endif
@end

MaccompatObjcWord maccompat_fixture_static_result;
MaccompatObjcWord maccompat_fixture_class_result;
MaccompatObjcWord maccompat_fixture_override_result;
MaccompatObjcWord maccompat_fixture_inherited_result;

int maccompat_fixture_objc_run(void)
{
    const MaccompatClass cls = (MaccompatClass)objc_getClass("MaccompatStaticRoot");
    if (!cls)
    {
        return 0;
    }
    MaccompatStaticRoot* receiver = (MaccompatStaticRoot*)class_createInstance(cls, 0);
    if (!receiver)
    {
        return 0;
    }
    maccompat_fixture_static_result = [receiver answer];
    maccompat_fixture_class_result = [MaccompatStaticRoot answer];
    object_dispose((MaccompatObject)receiver);
    const MaccompatClass child_class = (MaccompatClass)objc_getClass("MaccompatStaticChild");
    MaccompatStaticChild* child = (MaccompatStaticChild*)class_createInstance(child_class, 0);
    if (!child)
    {
        return 0;
    }
#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
    expected_receiver = child;
#endif
    maccompat_fixture_override_result = [child answer];
    maccompat_fixture_inherited_result = [MaccompatStaticChild answer];
    return !object_dispose((MaccompatObject)child);
}
