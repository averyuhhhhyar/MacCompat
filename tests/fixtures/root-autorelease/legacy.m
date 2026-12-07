// SPDX-License-Identifier: GPL-3.0-or-later
// Run with libobjc2 alone. The absence of _ARCCompatibleAutoreleasePool
// selects its legacy pool protocol, which the bundled Foundation never uses.
#include <objc/runtime.h>

#include <objc/objc-arc.h>

static unsigned overrides, releases;

__attribute__((objc_root_class))
@interface Probe
{
    Class isa;
}
+ (Class)class;
+ (id)new;
- (void)release;
- (id)autorelease;
@end

@implementation Probe
+ (Class)class
{
    return self;
}
+ (id)new
{
    return class_createInstance(self, 0);
}
- (void)release
{
    ++releases;
    object_dispose(self);
}
- (id)autorelease
{
    if (++overrides != 1)
    {
        __builtin_trap();
    }
    return objc_root_autorelease_np(self);
}
@end

@interface NSAutoreleasePool : Probe
@end

static Probe* pending;
static NSAutoreleasePool* current;

@implementation NSAutoreleasePool
+ (id)new
{
    current = [super new];
    return current;
}
+ (void)addObject:(id)object
{
    if (!current || pending)
    {
        __builtin_trap();
    }
    pending = object;
}
- (void)release
{
    [pending release];
    pending = nil;
    current = nil;
    object_dispose(self);
}
@end

int main(void)
{
    // A manual pool can exist before the first call to libobjc2's pool API.
    NSAutoreleasePool* manual = [NSAutoreleasePool new];
    Probe* first = [Probe new];
    if (objc_root_autorelease_np(first) != first || overrides || pending != first || releases)
    {
        return 1;
    }
    [manual release];
    if (releases != 1 || current || pending)
    {
        return 2;
    }

    void* token = objc_autoreleasePoolPush();
    Probe* object = [Probe new];
    // In this mode ordinary autorelease MUST still call the custom override.
    if (!token || objc_autorelease(object) != object || overrides != 1 || pending != object ||
        releases != 1)
    {
        return 3;
    }
    objc_autoreleasePoolPop(token);
    return pending || current || releases != 2;
}
