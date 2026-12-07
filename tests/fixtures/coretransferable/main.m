// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>
#include <stdio.h>

extern void* make_registered_provider(unsigned char byte);
#ifdef USE_COMPAT_RECEIVER
extern void logic_compat_install_item_provider_data(void);
#endif

int main(void)
{
    @autoreleasepool
    {
#ifdef USE_COMPAT_RECEIVER
        logic_compat_install_item_provider_data();
#endif
        NSItemProvider* empty = [NSItemProvider new];
        NSItemProvider* provider =
            (__bridge_transfer NSItemProvider*)make_registered_provider(0x41);
        if (!empty.registeredTypeIdentifiers || empty.registeredTypeIdentifiers.count != 0 ||
            ![provider.registeredTypeIdentifiers isEqual:@[ @"public.plain-text" ]])
        {
            NSLog(@"registered types: %@", provider.registeredTypeIdentifiers);
            return 12;
        }
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        __block NSData* output;
        __block NSError* failure;
        [provider loadDataRepresentationForTypeIdentifier:@"public.plain-text"
                                        completionHandler:^(NSData* data, NSError* error) {
                                          output = data;
                                          failure = error;
                                          dispatch_semaphore_signal(done);
                                        }];
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC)) ||
            failure || ![output isEqual:[NSData dataWithBytes:"MA" length:2]])
        {
            return 13;
        }
        [empty loadDataRepresentationForTypeIdentifier:@"public.plain-text"
                                     completionHandler:^(NSData* data, NSError* error) {
                                       output = data;
                                       failure = error;
                                       dispatch_semaphore_signal(done);
                                     }];
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC)) ||
            output || !failure)
        {
            return 14;
        }
        NSItemProvider* rejecting =
            (__bridge_transfer NSItemProvider*)make_registered_provider(0xff);
        [rejecting loadDataRepresentationForTypeIdentifier:@"public.plain-text"
                                         completionHandler:^(NSData* data, NSError* error) {
                                           output = data;
                                           failure = error;
                                           dispatch_semaphore_signal(done);
                                         }];
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC)) ||
            output || ![failure.domain isEqualToString:@"ExportProbe"] || failure.code != 41)
        {
            return 15;
        }
        puts("public.plain-text: 4d 41; separate empty provider rejected the load; ExportProbe 41 "
             "propagated");
        return 73;
    }
}
