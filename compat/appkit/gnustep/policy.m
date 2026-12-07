// SPDX-License-Identifier: GPL-3.0-or-later
#import "gnustep_support.h"

#import <AppKit/AppKit.h>

@implementation NSApplication (LogicCompatActivationPolicy)
- (BOOL)setActivationPolicy:(NSApplicationActivationPolicy)policy
{
    // Guests already run as ordinary windowed GNUstep applications. There is
    // no backend transition to an accessory or activation-prohibited process.
    return policy == NSApplicationActivationPolicyRegular;
}
@end

// Guest distributed notifications stay within this process.
@interface LogicCompatProcessNotificationCenter : NSDistributedNotificationCenter
{
    NSNotificationCenter* _center;
    // Distributed observers match the object by string value, a local center
    // by identity; equal strings are mapped to one instance.
    NSMutableDictionary* _objects;
}
@end

@implementation LogicCompatProcessNotificationCenter

+ (LogicCompatProcessNotificationCenter*)shared
{
    static LogicCompatProcessNotificationCenter* shared;
    @synchronized(self)
    {
        if (shared == nil)
        {
            // +alloc is disabled for this class cluster.
            shared = (LogicCompatProcessNotificationCenter*)NSAllocateObject(self, 0,
                                                                             NSDefaultMallocZone());
            shared->_center = [NSNotificationCenter new];
            shared->_objects = [NSMutableDictionary new];
        }
    }
    return shared;
}

- (NSString*)canonical:(NSString*)object
{
    if (object == nil)
    {
        return nil;
    }
    @synchronized(self)
    {
        NSString* known = [_objects objectForKey:object];
        if (known == nil)
        {
            known = [[object copy] autorelease];
            [_objects setObject:known forKey:known];
        }
        return known;
    }
}

- (void)logicCompatWaitForLocalPasteboardPort:(NSString*)name untilDate:(NSDate*)deadline
{
    NSPortNameServer* names = [NSPortNameServer systemDefaultPortNameServer];
    NSRunLoop* loop = [NSRunLoop currentRunLoop];
    while ([deadline timeIntervalSinceNow] > 0)
    {
        @autoreleasepool
        {
            if ([names portForName:name] != nil)
            {
                return;
            }
            NSDate* next = [deadline earlierDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
            [loop runUntilDate:next];
            // A run loop with no input sources may return immediately.
            [NSThread sleepUntilDate:next];
        }
    }
}

- (void)addObserver:(id)observer
              selector:(SEL)selector
                  name:(NSString*)name
                object:(NSString*)object
    suspensionBehavior:(NSNotificationSuspensionBehavior)behavior
{
    (void)behavior;
    [_center addObserver:observer selector:selector name:name object:[self canonical:object]];
}

- (void)addObserver:(id)observer
           selector:(SEL)selector
               name:(NSString*)name
             object:(NSString*)object
{
    [_center addObserver:observer selector:selector name:name object:[self canonical:object]];
}

- (void)removeObserver:(id)observer name:(NSString*)name object:(NSString*)object
{
    [_center removeObserver:observer name:name object:[self canonical:object]];
}

- (void)postNotificationName:(NSString*)name
                      object:(NSString*)object
                    userInfo:(NSDictionary*)userInfo
          deliverImmediately:(BOOL)immediately
{
    (void)immediately;
    [_center postNotificationName:name object:[self canonical:object] userInfo:userInfo];
}

- (void)postNotificationName:(NSString*)name
                      object:(NSString*)object
                    userInfo:(NSDictionary*)userInfo
{
    [self postNotificationName:name object:object userInfo:userInfo deliverImmediately:NO];
}

- (void)postNotificationName:(NSString*)name object:(NSString*)object
{
    [self postNotificationName:name object:object userInfo:nil deliverImmediately:NO];
}

- (void)postNotification:(NSNotification*)notification
{
    [self postNotificationName:[notification name]
                        object:[notification object]
                      userInfo:[notification userInfo]
            deliverImmediately:NO];
}

- (void)setSuspended:(BOOL)suspended
{
    (void)suspended;
}

- (BOOL)suspended
{
    return NO;
}

- (id)retain
{
    return self;
}

- (oneway void)release
{
}

@end

#pragma clang diagnostic push
// These categories deliberately replace methods of the library classes.
#pragma clang diagnostic ignored "-Wobjc-protocol-method-implementation"

@implementation NSDistributedNotificationCenter (LogicCompatContainment)
+ (NSDistributedNotificationCenter*)notificationCenterForType:(NSString*)type
{
    (void)type;
    return [LogicCompatProcessNotificationCenter shared];
}
@end

@implementation NSWorkspace (LogicCompatContainment)
// Every way NSWorkspace starts an application ends here.
- (BOOL)_launchApplication:(NSString*)application arguments:(NSArray*)arguments
{
    (void)arguments;
    NSLog(@"-[NSWorkspace launchApplication:]: starting %@ is not supported; reporting failure",
          application);
    return NO;
}
@end

@implementation NSGraphicsContext (LogicCompatCoreGraphics)
// The CoreGraphics functions in this library operate on the context itself.
- (CGContextRef)CGContext
{
    return (CGContextRef)self;
}
@end

#pragma clang diagnostic pop

void logic_compat_appkit_prepare(void)
{
    @autoreleasepool
    {
        // GNUstep otherwise maps an icon window for every application, and
        // in its default NeXT menu style rewrites a main menu when it is
        // installed: the first item is renamed and Quit moves to the top level.
        // The Macintosh style keeps the menu as the application built it.
        [[NSUserDefaults standardUserDefaults]
            registerDefaults:[NSDictionary
                                 dictionaryWithObjectsAndKeys:@"YES", @"GSSuppressAppIcon",
                                                              @"NSMacintoshInterfaceStyle",
                                                              @"NSMenuInterfaceStyle", nil]];
    }
}
