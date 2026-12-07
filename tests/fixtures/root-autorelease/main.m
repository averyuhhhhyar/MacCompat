// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

extern id _objc_rootAutorelease(id object);
extern id send_id(id receiver, SEL selector) __asm__("_objc_msgSend");
extern void* pthread_self(void);
extern const char* object_getClassName(id object);
extern int strcmp(const char* left, const char* right);

@interface NSConditionLock : NSObject
- (void)lock;
- (void)lockWhenCondition:(long)value;
- (void)unlockWithCondition:(long)value;
@end
@interface NSOperationQueue : NSObject
- (void)addOperationWithBlock:(void (^)(void))block;
- (void)waitUntilAllOperationsAreFinished;
@end
@interface NSNumber : NSObject
+ (instancetype)numberWithInt:(int)value;
- (int)intValue;
@end
@interface NSAutoreleasePool : NSObject
+ (unsigned)autoreleaseCountForObject:(id)object;
@end

struct Counts
{
    unsigned autoreleases, retains, releases, destroyed;
    void* release_thread;
};

@interface ManualRootProbe : NSObject
{
  @public
    struct Counts* counts;
}
@end

@implementation ManualRootProbe
- (id)autorelease
{
    if (++counts->autoreleases != 1)
    {
        __builtin_trap(); // A redispatch to this override would recurse.
    }
    return _objc_rootAutorelease(self);
}
- (id)retain
{
    ++counts->retains;
    return [super retain];
}
- (oneway void)release
{
    ++counts->releases;
    counts->release_thread = pthread_self();
    [super release];
}
- (void)dealloc
{
    ++counts->destroyed;
    [super dealloc];
}
@end

static ManualRootProbe* new_probe(struct Counts* counts)
{
    ManualRootProbe* object = [ManualRootProbe new];
    object->counts = counts;
    return object;
}

static int check_nested(void)
{
    struct Counts outer = {0}, inner = {0};
    @autoreleasepool
    {
        ManualRootProbe* first = new_probe(&outer);
        if (send_id(first, @selector(autorelease)) != first)
        {
            return 11;
        }
        ManualRootProbe* second = new_probe(&inner);
        [second retain];
        @autoreleasepool
        {
            if (_objc_rootAutorelease(second) != second || inner.autoreleases ||
                inner.retains != 1 || inner.releases || inner.destroyed)
            {
                return 12;
            }
        }
        if (inner.releases != 1 || inner.destroyed || outer.releases || outer.destroyed)
        {
            return 13;
        }
        [second release];
    }
    return outer.autoreleases == 1 && !outer.retains && outer.releases == 1 &&
                   outer.destroyed == 1 && inner.releases == 2 && inner.destroyed == 1
               ? 0
               : 14;
}

static int check_threads(void)
{
    NSConditionLock* gate = [NSConditionLock new];
    NSOperationQueue* queue = [NSOperationQueue new];
    struct Counts main_counts = {0};
    __block struct Counts worker_counts = {0};
    __block void* worker_thread;
    @autoreleasepool
    {
        _objc_rootAutorelease(new_probe(&main_counts));
        [queue addOperationWithBlock:^{
          worker_thread = pthread_self();
          @autoreleasepool
          {
              _objc_rootAutorelease(new_probe(&worker_counts));
              [gate lock];
              [gate unlockWithCondition:1];
              [gate lockWhenCondition:2];
              [gate unlockWithCondition:3];
          }
        }];
        [gate lockWhenCondition:1];
    }
    const int main_ok = main_counts.releases == 1 && main_counts.destroyed == 1 &&
                        main_counts.release_thread == pthread_self() && !worker_counts.releases;
    [gate unlockWithCondition:2];
    [queue waitUntilAllOperationsAreFinished];
    [queue release];
    [gate release];
    return main_ok && worker_thread != pthread_self() && worker_counts.releases == 1 &&
                   worker_counts.destroyed == 1 && worker_counts.release_thread == worker_thread
               ? 0
               : 21;
}

int main(void)
{
    NSNumber* small;
    @autoreleasepool
    {
        small = [NSNumber numberWithInt:12345];
        const unsigned before = [NSAutoreleasePool autoreleaseCountForObject:small];
        if (strcmp(object_getClassName(small), "NSSmallInt") != 0 ||
            _objc_rootAutorelease(small) != small || _objc_rootAutorelease(0) != 0 ||
            [NSAutoreleasePool autoreleaseCountForObject:small] != before)
        {
            return 1;
        }
    }
    if ([small intValue] != 12345)
    {
        return 2;
    }
    const int nested = check_nested();
    if (nested)
    {
        return nested;
    }
    const int threads = check_threads();
    if (threads)
    {
        return threads;
    }
    const int arc = check_arc_lifetime();
    return arc ? arc : 73;
}
