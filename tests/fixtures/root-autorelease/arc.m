// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

extern void* root_autorelease(void* object) __asm__("__objc_rootAutorelease");
static int destroyed;

@interface ARCRootProbe : NSObject
@end

@implementation ARCRootProbe
- (void)dealloc
{
    ++destroyed;
}
@end

int check_arc_lifetime(void)
{
    __weak id observer;
    @autoreleasepool
    {
        ARCRootProbe* owner = [ARCRootProbe new];
        observer = owner;
        void* transferred = (__bridge_retained void*)owner;
        if (root_autorelease(transferred) != transferred)
        {
            return 31;
        }
        owner = 0;
        if (destroyed)
        {
            return 32;
        }
    }
    return destroyed == 1 && observer == 0 ? 0 : 33;
}
