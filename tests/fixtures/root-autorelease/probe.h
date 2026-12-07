// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)new;
- (void)dealloc;
- (id)retain;
- (id)autorelease;
- (oneway void)release;
@end

int check_arc_lifetime(void);
