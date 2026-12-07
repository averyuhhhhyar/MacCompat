// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

// The host fixture supplies the same runtime lookup and write as a no-setter nib outlet.
int (*connect_outlet)(id receiver, const char* name, id value);
static unsigned retains, releases, destroyed;

@implementation ManualOutletDelegate
- (int)hasBorrowedAt:(void*)address
{
    return borrowed == address;
}
@end

@implementation OutletItem
- (id)retain
{
    ++retains;
    return [super retain];
}
- (oneway void)release
{
    ++releases;
    [super release];
}
- (void)dealloc
{
    ++destroyed;
    [super dealloc];
}
@end

static int lifetime(void)
{
    ManualOutletDelegate* delegate = [ManualOutletDelegate new];
    OutletItem* first = [OutletItem new];
    if (!connect_outlet(delegate, "aboutMenuItem", first))
    {
        return 11;
    }
    [first release];
    if (destroyed == 1 && retains == 0 && releases == 1)
    {
        return 12;
    }
    if (destroyed || retains != 1 || releases != 1)
    {
        return 19;
    }
    if (![delegate holdsItemAt:first])
    {
        return 13;
    }

    OutletItem* second = [OutletItem new];
    [delegate setValue:second forKey:@"aboutMenuItem"];
    [second release];
    if (destroyed != 1 || retains != 2 || releases != 3 || ![delegate holdsItemAt:second])
    {
        return 14;
    }
    if (!connect_outlet(delegate, "borrowed", second) || ![delegate hasBorrowedAt:second] ||
        !connect_outlet(delegate, "borrowed", 0) || retains != 2 || releases != 3)
    {
        return 15;
    }

    if (!connect_outlet(delegate, "firstPeer", second) ||
        !connect_outlet(delegate, "secondPeer", second) || retains != 4)
    {
        return 16;
    }
    if (!connect_outlet(delegate, "firstPeer", 0) || destroyed != 1 || releases != 4)
    {
        return 17;
    }
    // The guest destructors clear one slot in each declaring class.
    [delegate release];
    return destroyed == 2 && retains == 4 && releases == 6 ? 0 : 18;
}

@interface NSNibOutletConnector : NSObject
- (void)setSource:(id)object;
- (void)setDestination:(id)object;
- (void)setLabel:(NSString*)label;
- (void)establishConnection;
@end

@interface WeakTarget : NSObject
@end

static unsigned weak_targets_destroyed;
@implementation WeakTarget
- (void)dealloc
{
    ++weak_targets_destroyed;
    [super dealloc];
}
@end

static int weak_and_unsafe(void)
{
    ObserverDelegate* delegate = [ObserverDelegate new];
    WeakTarget* first = [WeakTarget new];
    WeakTarget* second = [WeakTarget new];
    @autoreleasepool
    {
        [delegate setValue:first forKey:@"weakItem"];
        [delegate setValue:first forKey:@"observer"];
        if (![delegate weakItemMatches:first] || [delegate valueForKey:@"weakItem"] != first ||
            ![delegate observerMatches:first] || [delegate valueForKey:@"observer"] != first)
        {
            return 31;
        }
        if (!connect_outlet(delegate, "weakItem", second) || ![delegate weakItemMatches:second] ||
            [delegate valueForKey:@"weakItem"] != second)
        {
            return 32;
        }
    }
    [first release];
    if (weak_targets_destroyed != 1)
    {
        return 33;
    }
    [delegate setValue:0 forKey:@"observer"];
    [second release];
    if (weak_targets_destroyed != 2 || ![delegate weakItemMatches:0] ||
        [delegate valueForKey:@"weakItem"])
    {
        return 34;
    }
    [delegate release];
    return 0;
}

extern Class objc_lookUpClass(const char* name);

static int nib_lifetime(void)
{
    OutletDelegate* delegate = [OutletDelegate new];
    OutletItem* item = [OutletItem new];
    NSNibOutletConnector* connector = [objc_lookUpClass("NSNibOutletConnector") new];
    if (!connector)
    {
        return 20;
    }
    [connector setSource:delegate];
    [connector setDestination:item];
    [connector setLabel:@"aboutMenuItem"];
    [connector establishConnection];
    [connector release];
    [item release];
    if (destroyed || retains != 2 || releases != 2 || ![delegate holdsItemAt:item])
    {
        return 21;
    }
    [delegate release];
    return destroyed == 1 && releases == 3 ? 0 : 22;
}

int main(int argc, char** argv)
{
    @autoreleasepool
    {
        if (argc == 2 && __builtin_strcmp(argv[1], "--nib") == 0)
        {
            return nib_lifetime();
        }
        const int status = lifetime();
        return status ? status : weak_and_unsafe();
    }
}
