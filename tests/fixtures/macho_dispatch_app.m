// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)new;
@end
@interface NSDate : NSObject
+ (instancetype)dateWithTimeIntervalSinceNow:(double)seconds;
+ (double)timeIntervalSinceReferenceDate;
@end
@interface NSRunLoop : NSObject
+ (instancetype)currentRunLoop;
- (void)runUntilDate:(NSDate*)date;
@end
@interface NSThread : NSObject
+ (signed char)isMainThread;
+ (void)detachNewThreadSelector:(SEL)selector toTarget:(id)target withObject:(id)object;
@end
@interface NSLock : NSObject
- (void)lock;
- (void)unlock;
@end

extern struct DispatchQueue _dispatch_main_q;
extern const struct DispatchType _dispatch_source_type_timer;
extern id dispatch_queue_attr_make_with_qos_class(id attr, unsigned qos, int relative_priority);
extern id dispatch_queue_create(const char* label, id attr) __attribute__((ns_returns_retained));
extern void dispatch_async(id queue, void (^block)(void));
extern void dispatch_after(unsigned long long when, id queue, void (^block)(void));
extern void dispatch_once(long* predicate, void (^block)(void));
extern void dispatch_once_f(long* predicate, void* context, void (*function)(void*));
extern unsigned long long dispatch_time(unsigned long long when, long long delta);
extern unsigned long long dispatch_walltime(const void* when, long long delta);
extern id dispatch_source_create(const struct DispatchType* type, unsigned long handle,
                                 unsigned long mask, id queue) __attribute__((ns_returns_retained));
extern void dispatch_source_set_event_handler(id source, void (^block)(void));
extern void dispatch_source_set_timer(id source, unsigned long long start,
                                      unsigned long long interval, unsigned long long leeway);
extern void dispatch_resume(id source);
extern void dispatch_source_cancel(id source);
extern void* guest_autorelease(void* object) __asm__("_objc_autorelease");

@interface DispatchChecks : NSObject
{
  @public
    int failed;
    int order;
    int once;
    int worker;
    int after;
    int fires;
}
- (void)submitFromWorker:(id)queue;
- (void)verifyCallback;
@end

@implementation DispatchChecks
- (void)verifyCallback
{
    if (![NSThread isMainThread])
    {
        __builtin_trap();
    }
}

- (void)submitFromWorker:(id)queue
{
    if ([NSThread isMainThread])
    {
        __builtin_trap();
    }
    dispatch_async(queue, ^{
      [self verifyCallback];
      self->worker += 1;
    });
}
@end

static void increment(void* value)
{
    ++*(int*)value;
}

static void service_run_loop(void)
{
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
}

@interface QueueCleanupSentinel : NSObject
@property(nonatomic, copy) void (^onRelease)(void);
@end

@implementation QueueCleanupSentinel
- (void)dealloc
{
    _onRelease();
}
@end

@interface QueueCapture : NSObject
@property(nonatomic, copy) void (^onRelease)(void);
- (void)keepAlive;
@end

@implementation QueueCapture
- (void)keepAlive
{
}

- (void)dealloc
{
    QueueCleanupSentinel* sentinel = [QueueCleanupSentinel new];
    sentinel.onRelease = _onRelease;
    // Put an owned reference in the pool without ARC's return-value shortcut.
    guest_autorelease((__bridge_retained void*)sentinel);
}
@end

static int check_private_queue(id main_queue)
{
    __weak id weak_attr;
    @autoreleasepool
    {
        // Sparkle requests this QoS on a serial queue.
        id attr = dispatch_queue_attr_make_with_qos_class(0, 0x19, 0);
        if (!attr)
        {
            return 8;
        }
        weak_attr = attr;
    }
    if (!weak_attr || weak_attr != dispatch_queue_attr_make_with_qos_class(0, 0x19, 0))
    {
        return 9;
    }
    id queue = dispatch_queue_create("org.maccompat.fixture.serial", weak_attr);
    if (!queue)
    {
        return 10;
    }

    __block int worker_order = 0;
    __block int main_result = 0;
    __block int cleanup_on_worker = 0;
    __block int cleanup_result = 0;
    NSLock* ready = [NSLock new];
    [ready lock];
    __weak id weak_queue = queue;
    dispatch_async(queue, ^{
      worker_order = [NSThread isMainThread] ? -1 : 1;
    });
    @autoreleasepool
    {
        QueueCapture* capture = [QueueCapture new];
        capture.onRelease = ^{
          cleanup_on_worker = [NSThread isMainThread] ? -1 : 1;
        };
        dispatch_async(queue, ^{
          [ready lock];
          [ready unlock];
          [capture keepAlive];
          const int worker_ok = worker_order == 1 && ![NSThread isMainThread];
          dispatch_async(main_queue, ^{
            main_result = worker_ok && [NSThread isMainThread] ? 1 : -1;
          });
        });
    }
    // The private-queue bridge drains its own pool after releasing each work item.
    dispatch_async(queue, ^{
      const int cleanup_status = cleanup_on_worker == 1 ? 1 : -1;
      dispatch_async(main_queue, ^{
        cleanup_result = cleanup_status;
      });
    });
    queue = 0;
    [ready unlock];
    for (unsigned i = 0; i < 100 && (!main_result || !cleanup_result); ++i)
    {
        service_run_loop();
    }
    if (weak_queue || main_result != 1)
    {
        return 11;
    }
    return cleanup_result == 1 ? 0 : (cleanup_result == 0 ? 12 : 13);
}

int main(void)
{
    DispatchChecks* checks = [DispatchChecks new];
    id queue = (__bridge id) & _dispatch_main_q;
    static long once_block;
    static long once_function;
    dispatch_once(&once_block, ^{
      ++checks->once;
    });
    dispatch_once(&once_block, ^{
      checks->failed = 1;
    });
    dispatch_once_f(&once_function, &checks->once, increment);
    dispatch_once_f(&once_function, &checks->once, increment);
    if (checks->once != 2 || once_block != -1 || once_function != -1 || checks->failed)
    {
        return 1;
    }

    if (dispatch_source_create(&_dispatch_source_type_timer, 1, 0, queue))
    {
        return 2;
    }
    __weak id weak_canceled;
    @autoreleasepool
    {
        id canceled = dispatch_source_create(&_dispatch_source_type_timer, 0, 0, queue);
        if (!canceled)
        {
            return 3;
        }
        weak_canceled = canceled;
        dispatch_source_set_event_handler(canceled, ^{
          checks->failed = 1;
        });
        dispatch_source_set_timer(canceled, dispatch_time(0, 0), ~0ULL, 0);
        dispatch_source_cancel(canceled);
    }
    if (weak_canceled)
    {
        return 4;
    }

    const double start = [NSDate timeIntervalSinceReferenceDate];
    dispatch_async(queue, ^{
      [checks verifyCallback];
      if (++checks->order != 1)
      {
          checks->failed = 1;
      }
      dispatch_async(queue, ^{
        if (++checks->order != 3)
        {
            checks->failed = 1;
        }
      });
      service_run_loop();
      if (checks->order != 1)
      {
          checks->failed = 1;
      }
    });
    dispatch_async(queue, ^{
      [checks verifyCallback];
      if (++checks->order != 2)
      {
          checks->failed = 1;
      }
    });
    dispatch_after(dispatch_time(0, 30000000), queue, ^{
      [checks verifyCallback];
      if ([NSDate timeIntervalSinceReferenceDate] - start < 0.015)
      {
          checks->failed = 1;
      }
      ++checks->after;
    });

    id timer = dispatch_source_create(&_dispatch_source_type_timer, 0, 0, queue);
    if (!timer)
    {
        return 5;
    }
    __weak DispatchChecks* weak_checks = checks;
    dispatch_source_set_event_handler(timer, ^{
      DispatchChecks* target = weak_checks;
      if (target)
      {
          [target verifyCallback];
          if ([NSDate timeIntervalSinceReferenceDate] - start < 0.015)
          {
              target->failed = 1;
          }
          ++target->fires;
      }
    });
    dispatch_source_set_timer(timer, dispatch_walltime(0, 30000000), ~0ULL, 1000000);
    dispatch_resume(timer);
    if (checks->order || checks->after || checks->fires)
    {
        return 6;
    }
    [NSThread detachNewThreadSelector:@selector(submitFromWorker:)
                             toTarget:checks
                           withObject:queue];
    for (unsigned i = 0; i < 100; ++i)
    {
        service_run_loop();
        if (checks->order == 3 && checks->worker && checks->after && checks->fires)
        {
            break;
        }
    }
    dispatch_source_cancel(timer);
    service_run_loop();
    const int private_result = check_private_queue(queue);
    if (private_result)
    {
        return private_result;
    }
    return !checks->failed && checks->order == 3 && checks->worker == 1 && checks->after == 1 &&
                   checks->fires == 1
               ? 0
               : 7;
}
