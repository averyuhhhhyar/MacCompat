// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>

typedef signed char BOOL;
#define YES ((BOOL)1)
#define NO ((BOOL)0)
#define nil ((id)0)

#define ENTER_POOL                                                                                 \
    @autoreleasepool                                                                               \
    {
#define LEAVE_POOL }
#define AUTORELEASE(object) [(object) autorelease]

__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)alloc;
+ (instancetype)new;
- (instancetype)init;
- (instancetype)retain;
- (instancetype)autorelease;
- (oneway void)release;
- (void)dealloc;
@end

@interface NSString : NSObject
+ (instancetype)stringWithFormat:(NSString*)format, ...;
@end

@class NSNotification;
