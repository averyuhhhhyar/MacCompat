// SPDX-License-Identifier: GPL-3.0-or-later
#import "guest_appkit.h"

static unsigned detach_notifications;

@interface ObservedLayoutManager : NSLayoutManager
@end

@implementation ObservedLayoutManager
- (void)textContainerChangedTextView:(NSTextContainer*)container
{
    [super textContainerChangedTextView:container];
    if (![container textView])
    {
        ++detach_notifications;
    }
}
@end

@interface NSTextView (TextNetworkConstruction)
- (NSTextContainer*)buildUpTextNetwork:(NSSize)size;
@end

@interface ObservedTextView : NSTextView
@end

@implementation ObservedTextView
- (NSTextContainer*)buildUpTextNetwork:(NSSize)size
{
    NSTextContainer* container = [super buildUpTextNetwork:size];
    ObservedLayoutManager* manager = [[ObservedLayoutManager alloc] init];
    [container replaceLayoutManager:manager];
    return container;
}
@end

BOOL check_text_network_teardown(void)
{
    __attribute__((objc_precise_lifetime)) NSTextStorage* storage = nil;
    NSTextContainer* container = nil;
    @autoreleasepool
    {
        __attribute__((objc_precise_lifetime)) NSTextView* view =
            [[ObservedTextView alloc] initWithFrame:NSMakeRect(0, 0, 10, 10)];
        storage = [view textStorage];
        container = [view textContainer];
        if (!storage || [container textView] != view)
        {
            NSLog(@"Text view did not install its layout manager");
            return NO;
        }
        detach_notifications = 0;
    }
    if ([container textView] != nil || detach_notifications != 1)
    {
        NSLog(@"After teardown: view still attached = %d, detach notifications = %u",
              [container textView] != nil, detach_notifications);
        return NO;
    }
    return YES;
}
