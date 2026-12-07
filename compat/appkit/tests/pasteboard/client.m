// SPDX-License-Identifier: GPL-3.0-or-later
#import "../../gnustep/gnustep_support.h"

#import <AppKit/NSPasteboard.h>
#import <Foundation/Foundation.h>
#include <time.h>

int main(void)
{
    @autoreleasepool
    {
        logic_compat_appkit_prepare();
        NSPortNameServer* names = [NSPortNameServer systemDefaultPortNameServer];
        NSString* service = @"GNUstepGSPasteboardServer";
        if ([names portForName:service] != nil)
        {
            NSLog(@"Expected an empty pasteboard service namespace");
            return 1;
        }

        struct timespec start, end;
        clock_gettime(CLOCK_MONOTONIC, &start);
        NSPasteboard* board = [NSPasteboard pasteboardWithUniqueName];
        clock_gettime(CLOCK_MONOTONIC, &end);
        double elapsed = end.tv_sec - start.tv_sec + (end.tv_nsec - start.tv_nsec) * 1e-9;
        if (!board || [names portForName:service] == nil || elapsed >= 3.0)
        {
            NSLog(@"Expected a registered pasteboard within three seconds (%.3f s)", elapsed);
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
