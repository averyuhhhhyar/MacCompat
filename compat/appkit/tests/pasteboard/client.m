// SPDX-License-Identifier: GPL-3.0-or-later
#import "../../gnustep/gnustep_support.h"

#import <AppKit/NSPasteboard.h>
#import <Foundation/Foundation.h>

static NSString* const service = @"GNUstepGSPasteboardServer";

@interface RegistrationSampler : NSObject
@property(nonatomic, readonly) unsigned readySamples;
@end

@implementation RegistrationSampler
- (void)sample:(NSTimer*)timer
{
    NSPortNameServer* names = [timer userInfo];
    if ([names portForName:service] != nil)
    {
        ++_readySamples;
    }
}
@end

int main(void)
{
    @autoreleasepool
    {
        logic_compat_appkit_prepare();
        NSPortNameServer* names = [NSPortNameServer systemDefaultPortNameServer];
        if ([names portForName:service] != nil)
        {
            NSLog(@"Expected an empty pasteboard service namespace");
            return 1;
        }

        // Only count run-loop turns after gpbs has registered.
        RegistrationSampler* sampler = [[[RegistrationSampler alloc] init] autorelease];
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:0.25
                                                          target:sampler
                                                        selector:@selector(sample:)
                                                        userInfo:names
                                                         repeats:YES];
        NSPasteboard* board = [NSPasteboard pasteboardWithUniqueName];
        [timer invalidate];
        if (!board || [names portForName:service] == nil)
        {
            NSLog(@"Cold pasteboard lookup did not produce a registered server");
            return 1;
        }
        if (sampler.readySamples >= 12)
        {
            NSLog(@"Pasteboard lookup still pending for %u samples with gpbs registered",
                  sampler.readySamples);
            return 1;
        }
        [board declareTypes:@[ NSStringPboardType ] owner:nil];
        if (![board setString:@"cold" forType:NSStringPboardType] ||
            ![[board stringForType:NSStringPboardType] isEqualToString:@"cold"])
        {
            NSLog(@"Named pasteboard round trip failed");
            return 1;
        }
        [board releaseGlobally];
    }
    return 0;
}
