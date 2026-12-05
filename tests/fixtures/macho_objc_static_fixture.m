// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_objc_fixture.h"

extern id objc_getClass(const char*);
extern MaccompatSelector sel_registerName(const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);

#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
#include <logic_compat/coregraphics/context.h>

extern signed char class_addMethod(MaccompatClass, MaccompatSelector, MaccompatObjcImp,
                                   const char*);
extern CGRect* call_stret_buffer(CGRect* result, id receiver,
                                 SEL selector) __asm__("_objc_msgSend_stret");

_Static_assert(sizeof(CGRect) == 32, "Intel CGRect must use a 32-byte return buffer");
static id expected_receiver;
static MaccompatSelector rect_selector;

static CGRect root_rect(id self, SEL command, int index, double scale)
{
    return (CGRect){
        {index, scale},
        {self == expected_receiver ? 19.5 : -1.0, command == (SEL)rect_selector ? 47.25 : -2.0}};
}

static CGRect child_rect(id self, SEL command, int index, double scale)
{
    return (CGRect){
        {index, scale},
        {self == expected_receiver ? 3.0 : -3.0, command == (SEL)rect_selector ? 4.0 : -4.0}};
}
#endif

__attribute__((objc_root_class))
@interface MaccompatStaticRoot
- (MaccompatObjcWord)answer;
+ (MaccompatObjcWord)answer;
@end

#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
@interface MaccompatStaticRoot (DynamicRect)
- (CGRect)rectForIndex:(int)index scale:(double)scale;
@end
#endif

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
    const CGRect rect = [super rectForIndex:-13 scale:2.75];
    if (rect.origin.x != -13 || rect.origin.y != 2.75 || rect.size.width != 19.5 ||
        rect.size.height != 47.25)
    {
        return 0;
    }
    const CGRect overridden = [self rectForIndex:17 scale:-1.25];
    if (overridden.origin.x != 17 || overridden.origin.y != -1.25 || overridden.size.width != 3 ||
        overridden.size.height != 4)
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
#ifdef MACCOMPAT_FIXTURE_SUPER_SEND
    rect_selector = sel_registerName("rectForIndex:scale:");
    // Call the messenger ABI directly: Clang can bypass it and zero the
    // expression result itself when an Objective-C receiver is nil.
    CGRect untouched = {{1, 2}, {3, 4}};
    if (call_stret_buffer(&untouched, (id)0, (SEL)rect_selector) != &untouched ||
        untouched.origin.x != 1 || untouched.origin.y != 2 || untouched.size.width != 3 ||
        untouched.size.height != 4)
    {
        return 0;
    }
    const char* rect_types = "{CGRect={CGPoint=dd}{CGSize=dd}}28@0:8i16d20";
    if (!class_addMethod(cls, rect_selector, (MaccompatObjcImp)root_rect, rect_types) ||
        !class_addMethod(child_class, rect_selector, (MaccompatObjcImp)child_rect, rect_types))
    {
        return 0;
    }
#endif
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
