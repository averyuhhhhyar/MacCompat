// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef MACCOMPAT_SDK_FREE
#import "guest_appkit.h"
#else
#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#endif

#ifdef MACCOMPAT_VERIFY_TEXT_NETWORK
extern BOOL check_text_network_teardown(void);
#endif

@interface AppDelegate : NSObject <NSApplicationDelegate>
{
    NSWindow* window;
}
- (void)sayHello:(id)sender;
@end

@implementation AppDelegate
- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    (void)notification;
    window =
        [[NSWindow alloc] initWithContentRect:NSMakeRect(200, 200, 300, 150)
                                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                              NSWindowStyleMaskMiniaturizable
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    [window setReleasedWhenClosed:NO];
    [window setTitle:@"Hello App"];
    NSButton* button = [[NSButton alloc] initWithFrame:NSMakeRect(90, 55, 120, 32)];
    [button setTitle:@"Say Hello"];
    [button setTarget:self];
    [button setAction:@selector(sayHello:)];
    [[window contentView] addSubview:button];
    [window makeKeyAndOrderFront:nil];
}

- (void)sayHello:(id)sender
{
    (void)sender;
    @autoreleasepool
    {
        NSAlert* alert = [[NSAlert alloc] init];
        [alert setMessageText:@"Hello, World!"];
        [alert setInformativeText:@"Click OK to return to Hello App."];
        [alert addButtonWithTitle:@"OK"];
        long response = [alert runModal];
        NSLog(@"Dismissed: %@ (response %ld)", [alert messageText], response);
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)sender
{
    (void)sender;
    return YES;
}
@end

int main(void)
{
    @autoreleasepool
    {
        NSApplication* app = [NSApplication sharedApplication];
        __attribute__((objc_precise_lifetime)) AppDelegate* delegate = [[AppDelegate alloc] init];
        [app setDelegate:delegate];
        if (![app setActivationPolicy:NSApplicationActivationPolicyRegular])
        {
            return 1;
        }
#ifdef MACCOMPAT_VERIFY_TEXT_NETWORK
        if (!check_text_network_teardown())
        {
            NSLog(@"Text network teardown failed");
            return 2;
        }
#endif
        [app run];
    }
    return 0;
}
