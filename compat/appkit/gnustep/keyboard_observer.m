// SPDX-License-Identifier: GPL-3.0-or-later
#import <logic_compat/appkit/gnustep_support.h>

#import <AppKit/AppKit.h>

#include <logic_compat/platform/x11_keyboard.h>

@interface LogicCompatLayoutObserver : NSObject
{
  @public
    const void* _identity;
    LogicCompatNotificationCallback _callback;
}
@end

@implementation LogicCompatLayoutObserver
@end

static const unsigned char distributed_center;

static NSArray<NSString*>* observation_modes(void)
{
    return @[ NSDefaultRunLoopMode, NSModalPanelRunLoopMode, NSEventTrackingRunLoopMode ];
}

@interface LogicCompatKeyboardObserver : NSObject <RunLoopEvents>
{
    void* _watch;
    BOOL _delivering;
    NSMutableArray<LogicCompatLayoutObserver*>* _observers;
}
- (BOOL)startListening;
- (void)addObserver:(const void*)identity callback:(LogicCompatNotificationCallback)callback;
- (void)removeObserver:(const void*)identity;
@end

@implementation LogicCompatKeyboardObserver
- (BOOL)startListening
{
    if (_watch)
    {
        return YES;
    }
    _watch = logic_x11_open_keyboard_watch();
    if (!_watch)
    {
        return NO;
    }
    void* descriptor = (void*)(intptr_t)logic_x11_keyboard_watch_fd(_watch);
    NSRunLoop* loop = [NSRunLoop mainRunLoop];
    for (NSString* mode in observation_modes())
    {
        [loop addEvent:descriptor type:ET_RDESC watcher:self forMode:mode];
    }
    return YES;
}

- (void)addObserver:(const void*)identity callback:(LogicCompatNotificationCallback)callback
{
    if (![self startListening])
    {
        return;
    }
    if (!_observers)
    {
        _observers = [NSMutableArray new];
    }
    LogicCompatLayoutObserver* entry = [LogicCompatLayoutObserver new];
    entry->_identity = identity;
    entry->_callback = callback;
    [_observers addObject:entry];
    [entry release];
}

- (void)removeObserver:(const void*)identity
{
    for (NSUInteger i = [_observers count]; i > 0; --i)
    {
        if ([_observers objectAtIndex:i - 1]->_identity == identity)
        {
            [_observers removeObjectAtIndex:i - 1];
        }
    }
    if ([_observers count] == 0 && _watch)
    {
        void* descriptor = (void*)(intptr_t)logic_x11_keyboard_watch_fd(_watch);
        NSRunLoop* loop = [NSRunLoop mainRunLoop];
        for (NSString* mode in observation_modes())
        {
            [loop removeEvent:descriptor type:ET_RDESC forMode:mode all:YES];
        }
        logic_x11_close_keyboard_watch(_watch);
        _watch = NULL;
    }
}

- (BOOL)runLoopShouldBlock:(BOOL*)shouldTrigger
{
    *shouldTrigger = !_delivering && _watch && logic_x11_keyboard_watch_has_buffered_events(_watch);
    return _watch && !_delivering && !*shouldTrigger;
}

- (void)receivedEvent:(void*)data
                 type:(RunLoopEventType)type
                extra:(void*)extra
              forMode:(NSString*)mode
{
    (void)data;
    (void)type;
    (void)extra;
    (void)mode;
    if (_delivering || !_watch)
    {
        return;
    }

    if (logic_x11_keyboard_watch_drain_changes(_watch))
    {
        _delivering = YES;
        NSArray* snapshot = [_observers copy];
        // Callbacks can remove registrations or add new ones.
        for (LogicCompatLayoutObserver* entry in snapshot)
        {
            if ([_observers containsObject:entry])
            {
                entry->_callback(&distributed_center, (void*)entry->_identity,
                                 logic_compat_tis_keyboard_source_changed, NULL, NULL);
            }
        }
        [snapshot release];
        _delivering = NO;
    }
}
@end

// Registration, removal, and delivery use the main thread's run loop.
static LogicCompatKeyboardObserver* keyboard_observer;

static BOOL is_layout_name(const void* name)
{
    return [(id)name isKindOfClass:[NSString class]] &&
           [(NSString*)name isEqualToString:(NSString*)logic_compat_tis_keyboard_source_changed];
}

const void* logic_compat_cf_distributed_center(void)
{
    return &distributed_center;
}

void logic_compat_cf_add_observer(const void* center, const void* observer,
                                  LogicCompatNotificationCallback callback, const void* name,
                                  const void* object, int64_t behavior)
{
    if (center != &distributed_center || !callback || object || behavior != 4 ||
        ![NSThread isMainThread] || !is_layout_name(name))
    {
        return;
    }
    if (!keyboard_observer)
    {
        keyboard_observer = [LogicCompatKeyboardObserver new];
    }
    [keyboard_observer addObserver:observer callback:callback];
}

void logic_compat_cf_remove_observer(const void* center, const void* observer, const void* name,
                                     const void* object)
{
    if (center == &distributed_center && !object && [NSThread isMainThread] &&
        (!name || is_layout_name(name)))
    {
        [keyboard_observer removeObserver:observer];
    }
}
