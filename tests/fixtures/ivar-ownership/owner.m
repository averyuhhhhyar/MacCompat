// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

@implementation OutletDelegate
- (int)holdsItemAt:(void*)address
{
    return (__bridge void*)aboutMenuItem == address;
}
@end

@implementation MixedDelegate
@end

@implementation ObserverDelegate
- (int)weakItemMatches:(void*)address
{
    return (__bridge void*)weakItem == address;
}
- (int)observerMatches:(void*)address
{
    return (__bridge void*)observer == address;
}
@end

#if defined(AGGREGATE_OUTLET)
@interface UnsupportedOutlet : NSObject
{
    id items[2];
}
@end
@implementation UnsupportedOutlet
@end
#elif defined(WEAK_AGGREGATE)
@interface UnsupportedOutlet : NSObject
{
    __weak id items[2];
}
@end
@implementation UnsupportedOutlet
@end
#endif
