// SPDX-License-Identifier: GPL-3.0-or-later
@interface NSObject
- (void)dealloc;
@end
@interface NSException : NSObject
@end

unsigned subclass_deallocations;
@interface GuestException : NSException
@end
@implementation GuestException
- (void)dealloc
{
    ++subclass_deallocations;
    [super dealloc];
}
@end
