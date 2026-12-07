// SPDX-License-Identifier: GPL-3.0-or-later
@class NSString;

__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)new;
- (id)retain;
- (oneway void)release;
- (void)dealloc;
- (void)setValue:(id)value forKey:(NSString*)key;
- (id)valueForKey:(NSString*)key;
@end

@interface OutletItem : NSObject
@end

@interface OutletDelegate : NSObject
{
    OutletItem* aboutMenuItem;
}
- (int)holdsItemAt:(void*)address;
@end

@interface MixedDelegate : OutletDelegate
{
    long tag;
    id firstPeer;
    id secondPeer;
}
@end

@interface ManualOutletDelegate : MixedDelegate
{
    __unsafe_unretained id borrowed;
}
- (int)hasBorrowedAt:(void*)address;
@end

@interface ObserverDelegate : NSObject
{
    __weak id weakItem;
    __unsafe_unretained id observer;
    id ownedItem;
}
- (int)weakItemMatches:(void*)address;
- (int)observerMatches:(void*)address;
@end
