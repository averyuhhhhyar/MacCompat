// SPDX-License-Identifier: GPL-3.0-or-later
#import <logic_compat/appkit/gnustep_support.h>

#import <AppKit/AppKit.h>

#include <X11/XKBlib.h>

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
    Display* _display;
    int _xkbEvent;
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
    if (_display)
    {
        return YES;
    }
    _display = XOpenDisplay(NULL);
    if (!_display)
    {
        return NO;
    }
    int major = XkbMajorVersion;
    int minor = XkbMinorVersion;
    const unsigned events = XkbMapNotifyMask | XkbNewKeyboardNotifyMask;
    if (!XkbQueryExtension(_display, NULL, &_xkbEvent, NULL, &major, &minor) ||
        !XkbSelectEvents(_display, XkbUseCoreKbd, events, events) ||
        !XkbSelectEventDetails(_display, XkbUseCoreKbd, XkbStateNotify, XkbAllStateComponentsMask,
                               XkbGroupStateMask))
    {
        XCloseDisplay(_display);
        _display = NULL;
        return NO;
    }
    // Confirm event selection before the caller can signal another X client.
    XSync(_display, False);
    NSRunLoop* loop = [NSRunLoop mainRunLoop];
    for (NSString* mode in observation_modes())
    {
        [loop addEvent:(void*)(intptr_t)ConnectionNumber(_display)
                  type:ET_RDESC
               watcher:self
               forMode:mode];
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
    if ([_observers count] == 0 && _display)
    {
        NSRunLoop* loop = [NSRunLoop mainRunLoop];
        for (NSString* mode in observation_modes())
        {
            [loop removeEvent:(void*)(intptr_t)ConnectionNumber(_display)
                         type:ET_RDESC
                      forMode:mode
                          all:YES];
        }
        XCloseDisplay(_display);
        _display = NULL;
    }
}

- (BOOL)runLoopShouldBlock:(BOOL*)shouldTrigger
{
    *shouldTrigger = !_delivering && _display && XEventsQueued(_display, QueuedAlready) != 0;
    return _display && !_delivering && !*shouldTrigger;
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
    if (_delivering || !_display)
    {
        return;
    }

    BOOL changed = NO;
    for (int pending = XEventsQueued(_display, QueuedAfterReading); pending > 0; --pending)
    {
        XkbEvent event;
        XNextEvent(_display, &event.core);
        if (event.type == _xkbEvent &&
            (event.any.xkb_type == XkbMapNotify || event.any.xkb_type == XkbNewKeyboardNotify ||
             (event.any.xkb_type == XkbStateNotify &&
              (event.state.changed & XkbGroupStateMask) != 0)))
        {
            changed = YES;
        }
    }
    if (changed)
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
