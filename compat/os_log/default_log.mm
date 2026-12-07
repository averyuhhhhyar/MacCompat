// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/NSObject.h>

// The Darwin global is a borrowed object with an immortal OS-object retain count.
@interface LogicCompatDefaultLog : NSObject
@end

@implementation LogicCompatDefaultLog
- (instancetype)retain
{
    return self;
}
- (oneway void)release
{
}
- (instancetype)autorelease
{
    return self;
}
- (NSUInteger)retainCount
{
    return NSUIntegerMax;
}
@end

extern "C" id logic_compat_default_log()
{
    static id const log = [LogicCompatDefaultLog new];
    return log;
}
