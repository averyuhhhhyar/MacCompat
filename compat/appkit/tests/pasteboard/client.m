// SPDX-License-Identifier: GPL-3.0-or-later
#import "../../gnustep/gnustep_support.h"

#import <AppKit/NSPasteboard.h>
#import <Foundation/Foundation.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>

static NSString* const service = @"GNUstepGSPasteboardServer";

typedef struct
{
    atomic_bool finished;
    double lastAbsentFrom;
    double firstPresentBy;
} Registration;

static double monotonicTime(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec + now.tv_nsec * 1e-9;
}

static void* observeRegistration(void* argument)
{
    Registration* registration = argument;
    @autoreleasepool
    {
        NSPortNameServer* names = [NSPortNameServer systemDefaultPortNameServer];
        for (;;)
        {
            @autoreleasepool
            {
                bool finalLookup = atomic_load(&registration->finished);
                double lookupStart = monotonicTime();
                if ([names portForName:service] != nil)
                {
                    registration->firstPresentBy = monotonicTime();
                    break;
                }
                registration->lastAbsentFrom = lookupStart;
                if (finalLookup)
                {
                    break;
                }
                [NSThread sleepForTimeInterval:0.05];
            }
        }
    }
    return NULL;
}

int main(void)
{
    @autoreleasepool
    {
        logic_compat_appkit_prepare();
        NSPortNameServer* names = [NSPortNameServer systemDefaultPortNameServer];
        Registration registration = {
            .finished = false, .lastAbsentFrom = monotonicTime(), .firstPresentBy = -1.0};
        if ([names portForName:service] != nil)
        {
            NSLog(@"Expected an empty pasteboard service namespace");
            return 1;
        }

        pthread_t observer;
        if (pthread_create(&observer, NULL, observeRegistration, &registration) != 0)
        {
            NSLog(@"Could not start pasteboard registration observer");
            return 1;
        }
        NSPasteboard* board = [NSPasteboard pasteboardWithUniqueName];
        double completedAt = monotonicTime();
        atomic_store(&registration.finished, true);
        pthread_join(observer, NULL);
        if (!board || registration.firstPresentBy < 0.0)
        {
            NSLog(@"Cold pasteboard lookup did not produce a registered server");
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
        double minimumDelay = completedAt - registration.firstPresentBy;
        double maximumDelay = completedAt - registration.lastAbsentFrom;
        if (minimumDelay >= 3.0)
        {
            NSLog(@"Pasteboard lookup returned at least %.3f s after gpbs registered",
                  minimumDelay);
            return 1;
        }
        if (maximumDelay >= 3.0)
        {
            NSLog(@"Inconclusive registration timing: delay could have been as long as %.3f s",
                  maximumDelay);
            return 75;
        }
    }
    return 0;
}
