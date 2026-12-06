// SPDX-License-Identifier: GPL-3.0-or-later
#include <Block.h>
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/eventfd.h>

#include <logic_compat/dispatch/dispatch_bridge.h>

// Linux libdispatch's run-loop SPI, used by GNUstep's native dispatch integration.
extern int _dispatch_get_main_queue_handle_4CF(void);
extern void _dispatch_main_queue_callback_4CF(void* unused);

@interface LogicCompatDispatchMainQueue : NSObject <RunLoopEvents>
{
    BOOL _draining;
}
@end

@implementation LogicCompatDispatchMainQueue
- (BOOL)runLoopShouldBlock:(BOOL*)shouldTrigger
{
    // Keep a nested run loop from consuming a wakeup the outer drain cannot service.
    *shouldTrigger = NO;
    return !_draining;
}

- (void)receivedEvent:(void*)data
                 type:(RunLoopEventType)type
                extra:(void*)extra
              forMode:(NSString*)mode
{
    (void)type;
    (void)extra;
    (void)mode;
    eventfd_t wakeups;
    int result;
    do
    {
        result = eventfd_read((int)(intptr_t)data, &wakeups);
    } while (result != 0 && errno == EINTR);
    if (result == 0)
    {
        _draining = YES;
        _dispatch_main_queue_callback_4CF(NULL);
        _draining = NO;
    }
    else if (errno != EAGAIN)
    {
        perror("logic-compat: dispatch main queue wakeup");
        abort();
    }
}
@end

// The native Linux queue is not an Objective-C object. A permanent class
// token can be retained by guest ARC without touching the native queue.
const void* logic_compat_dispatch_main_queue(void)
{
    return (__bridge const void*)[LogicCompatDispatchMainQueue class];
}

void logic_compat_dispatch_prepare(void)
{
    static LogicCompatDispatchMainQueue* watcher;
    if (!watcher)
    {
        watcher = [LogicCompatDispatchMainQueue new];
        const int fd = _dispatch_get_main_queue_handle_4CF();
        NSRunLoop* loop = [NSRunLoop mainRunLoop];
        for (NSString* mode in
             @[ NSDefaultRunLoopMode, @"NSModalPanelRunLoopMode", @"NSEventTrackingRunLoopMode" ])
        {
            [loop addEvent:(void*)(intptr_t)fd type:ET_RDESC watcher:watcher forMode:mode];
        }
    }
}

static dispatch_queue_t main_queue(const void* queue)
{
    if (queue != logic_compat_dispatch_main_queue())
    {
        fputs("logic-compat: dispatch only supports the guest main queue\n", stderr);
        abort();
    }
    return dispatch_get_main_queue();
}

const void* logic_compat_dispatch_timer_type(void)
{
    return DISPATCH_SOURCE_TYPE_TIMER;
}

@interface LogicCompatDispatchQueueAttributes : NSObject
@property(nonatomic, readonly) dispatch_queue_attr_t attributes;
- (instancetype)initWithAttributes:(dispatch_queue_attr_t)attributes;
@end

@implementation LogicCompatDispatchQueueAttributes
- (instancetype)initWithAttributes:(dispatch_queue_attr_t)attributes
{
    if ((self = [super init]))
    {
        // The native attributes are immutable entries in libdispatch's static table.
        _attributes = attributes;
    }
    return self;
}
@end

@interface LogicCompatDispatchQueue : NSObject
@property(nonatomic, readonly) dispatch_queue_t queue;
- (instancetype)initWithLabel:(const char*)label attributes:(dispatch_queue_attr_t)attributes;
@end

@implementation LogicCompatDispatchQueue
- (instancetype)initWithLabel:(const char*)label attributes:(dispatch_queue_attr_t)attributes
{
    if ((self = [super init]))
    {
        _queue = dispatch_queue_create(label, attributes);
        if (!_queue)
        {
            return nil;
        }
    }
    return self;
}

- (void)dealloc
{
    if (_queue)
    {
        dispatch_release(_queue);
    }
}
@end

id logic_compat_dispatch_queue_attr_make_with_qos_class(const void* attr, unsigned qos,
                                                        int relative_priority)
{
    LogicCompatDispatchQueueAttributes* old = (__bridge LogicCompatDispatchQueueAttributes*)attr;
    if (old && ![old isKindOfClass:[LogicCompatDispatchQueueAttributes class]])
    {
        return nil;
    }
    const dispatch_queue_attr_t existing = old.attributes;
    const dispatch_queue_attr_t attributes =
        dispatch_queue_attr_make_with_qos_class(existing, qos, relative_priority);
    if (!attributes)
    {
        return nil;
    }
    if (attributes == existing)
    {
        return old;
    }
    // The native attribute table has process lifetime; borrowed guest handles must too.
    static NSMutableDictionary<NSValue*, LogicCompatDispatchQueueAttributes*>* wrappers;
    @autoreleasepool
    {
        @synchronized([LogicCompatDispatchQueueAttributes class])
        {
            if (!wrappers)
            {
                wrappers = [NSMutableDictionary new];
            }
            NSValue* key = [NSValue valueWithPointer:attributes];
            LogicCompatDispatchQueueAttributes* wrapper = [wrappers objectForKey:key];
            if (!wrapper)
            {
                wrapper =
                    [[LogicCompatDispatchQueueAttributes alloc] initWithAttributes:attributes];
                [wrappers setObject:wrapper forKey:key];
            }
            return wrapper;
        }
    }
}

void* logic_compat_dispatch_queue_create(const char* label, const void* attr)
{
    LogicCompatDispatchQueueAttributes* attributes =
        (__bridge LogicCompatDispatchQueueAttributes*)attr;
    if (attributes && ![attributes isKindOfClass:[LogicCompatDispatchQueueAttributes class]])
    {
        return NULL;
    }
    return (__bridge_retained void*)[[LogicCompatDispatchQueue alloc]
        initWithLabel:label
           attributes:attributes.attributes];
}

@interface LogicCompatDispatchTimer : NSObject
@property(nonatomic, readonly) dispatch_source_t source;
@end

@implementation LogicCompatDispatchTimer
- (instancetype)init
{
    if ((self = [super init]))
    {
        _source =
            dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        if (!_source)
        {
            return nil;
        }
    }
    return self;
}

- (void)dealloc
{
    if (_source)
    {
        dispatch_source_cancel(_source);
        // A source released before resume must still finish cancellation.
        dispatch_activate(_source);
        dispatch_release(_source);
    }
}
@end

static dispatch_source_t timer_source(const void* source)
{
    LogicCompatDispatchTimer* timer = (__bridge LogicCompatDispatchTimer*)source;
    if (![timer isKindOfClass:[LogicCompatDispatchTimer class]])
    {
        fputs("logic-compat: dispatch expected a guest timer source\n", stderr);
        abort();
    }
    return timer.source;
}

void* logic_compat_dispatch_source_create(const void* type, uintptr_t handle, unsigned long mask,
                                          const void* queue)
{
    if (type != logic_compat_dispatch_timer_type() || handle || mask ||
        queue != logic_compat_dispatch_main_queue())
    {
        return NULL;
    }
    return (__bridge_retained void*)[LogicCompatDispatchTimer new];
}

static void invoke_private_callback(void* context)
{
    @autoreleasepool
    {
        __unsafe_unretained dispatch_block_t callback = (__bridge dispatch_block_t)context;
        callback();
        _Block_release(context);
    }
}

void logic_compat_dispatch_async(const void* queue, const void* block)
{
    if (queue == logic_compat_dispatch_main_queue())
    {
        dispatch_async(dispatch_get_main_queue(), (__bridge dispatch_block_t)block);
        return;
    }
    LogicCompatDispatchQueue* worker = (__bridge LogicCompatDispatchQueue*)queue;
    if (![worker isKindOfClass:[LogicCompatDispatchQueue class]])
    {
        fputs("logic-compat: dispatch expected a guest queue\n", stderr);
        abort();
    }
    dispatch_async_f(worker.queue, _Block_copy(block), invoke_private_callback);
}

void logic_compat_dispatch_after(uint64_t when, const void* queue, const void* block)
{
    dispatch_after(when, main_queue(queue), (__bridge dispatch_block_t)block);
}

void logic_compat_dispatch_once(intptr_t* predicate, const void* block)
{
    // Retaining a libobjc2 stack block can return a heap copy. Once borrows the block.
    __unsafe_unretained dispatch_block_t callback = (__bridge dispatch_block_t)block;
    dispatch_once(predicate, callback);
}

void logic_compat_dispatch_once_f(intptr_t* predicate, void* context, void (*function)(void*))
{
    dispatch_once_f(predicate, context, function);
}

uint64_t logic_compat_dispatch_time(uint64_t when, int64_t delta)
{
    return dispatch_time(when, delta);
}

uint64_t logic_compat_dispatch_walltime(const struct timespec* when, int64_t delta)
{
    return dispatch_walltime(when, delta);
}

void logic_compat_dispatch_source_set_event_handler(const void* source, const void* block)
{
    dispatch_source_set_event_handler(timer_source(source), (__bridge dispatch_block_t)block);
}

void logic_compat_dispatch_source_set_timer(const void* source, uint64_t start, uint64_t interval,
                                            uint64_t leeway)
{
    dispatch_source_set_timer(timer_source(source), start, interval, leeway);
}

void logic_compat_dispatch_resume(const void* source)
{
    dispatch_resume(timer_source(source));
}

void logic_compat_dispatch_source_cancel(const void* source)
{
    dispatch_source_cancel(timer_source(source));
}
