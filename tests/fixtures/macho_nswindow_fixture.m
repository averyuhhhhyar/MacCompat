// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_nswindow_fixture.h"
#include <logic_compat/gui/window.h>

extern MaccompatObject maccompat_fixture_nswindow_receiver(void);
extern int maccompat_fixture_nswindow_wait_for_close(void);
extern id objc_getClass(const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);
#ifdef MACCOMPAT_FIXTURE_APP_LOOP
#include "macho_window_pixels.h"

extern int maccompat_fixture_nswindow_post_close(void);
extern int maccompat_fixture_nswindow_present(const unsigned char*, size_t, size_t, int);
extern MaccompatClass objc_allocateClassPair(MaccompatClass, const char*, size_t);
extern void objc_registerClassPair(MaccompatClass);
extern void objc_disposeClassPair(MaccompatClass);
extern MaccompatSelector sel_registerName(const char*);
extern signed char class_addMethod(MaccompatClass, MaccompatSelector, MaccompatObjcImp,
                                   const char*);
#endif

typedef struct CGPoint
{
    double x, y;
} CGPoint;
typedef struct CGSize
{
    double width, height;
} CGSize;
typedef struct CGRect
{
    CGPoint origin;
    CGSize size;
} CGRect;

@interface NSWindow
+ (instancetype)alloc;
- (instancetype)initWithContentRect:(CGRect)rect
                          styleMask:(unsigned long)style
                            backing:(unsigned long)backing
                              defer:(signed char)defer;
- (void)orderFront:(id)sender;
- (signed char)makeFirstResponder:(id)responder;
- (void)setDelegate:(id)delegate;
- (signed char)isVisible;
- (void)close;
- (void)release;
@end

#ifdef MACCOMPAT_FIXTURE_APP_LOOP
@interface NSApplication
+ (NSApplication*)sharedApplication;
- (void)run;
- (void)stop:(id)sender;
@end

@interface NSEvent
- (unsigned long)type;
- (unsigned short)keyCode;
@end

static NSApplication* application;
static NSWindow* expected_window;
static int close_requests;
static int key_events;
static int repainted;

static void key_down(MaccompatObject self, MaccompatSelector command, MaccompatObject event)
{
    (void)self;
    (void)command;
    ++key_events;
    NSEvent* key_event = (NSEvent*)event;
    if ([key_event type] == 10 && [key_event keyCode] == 0x31 && [expected_window isVisible])
    {
        draw_frame(MACCOMPAT_FIXTURE_RGB_AFTER_SPACE);
        repainted = maccompat_fixture_nswindow_present((const unsigned char*)&frame, sizeof(frame),
                                                       frame_pitch, 1);
    }
    [application stop:expected_window];
}

static signed char should_close(MaccompatObject self, MaccompatSelector command,
                                MaccompatObject sender)
{
    (void)self;
    (void)command;
    NSWindow* window = (NSWindow*)sender;
    [application stop:window];
    if (window != expected_window || ![window isVisible])
    {
        return 0;
    }
    return ++close_requests == 2;
}

static int run_application(NSWindow* window, id incompatible_responder)
{
    const Class application_class = (Class)objc_getClass("NSApplication");
    application = [application_class sharedApplication];
    if (!application || application != [application_class sharedApplication] || ![window isVisible])
    {
        return 0;
    }
    const MaccompatClass delegate_class = objc_allocateClassPair(0, "MaccompatCloseDelegate", 0);
    if (!delegate_class ||
        !class_addMethod(delegate_class, sel_registerName("windowShouldClose:"),
                         (MaccompatObjcImp)should_close, "c24@0:8@16") ||
        !class_addMethod(delegate_class, sel_registerName("keyDown:"), (MaccompatObjcImp)key_down,
                         "v24@0:8@16"))
    {
        objc_disposeClassPair(delegate_class);
        return 0;
    }
    objc_registerClassPair(delegate_class);
    const MaccompatObject delegate = class_createInstance(delegate_class, 0);
    expected_window = window;
    [window setDelegate:(id)delegate];
    draw_frame(MACCOMPAT_FIXTURE_RGB_TOP_LEFT);
    int completed = 0;
    if (delegate && [window makeFirstResponder:(id)delegate] &&
        ![window makeFirstResponder:incompatible_responder] &&
        maccompat_fixture_nswindow_present((const unsigned char*)&frame, sizeof(frame), frame_pitch,
                                           0))
    {
        [application run];
        if (key_events == 1 && repainted && [window isVisible] &&
            maccompat_fixture_nswindow_post_close())
        {
            [application run];
            if (close_requests == 1 && [window isVisible] &&
                maccompat_fixture_nswindow_post_close())
            {
                [application run];
                completed = close_requests == 2 && key_events == 1 && ![window isVisible];
            }
        }
    }
    [window makeFirstResponder:(id)0];
    [window setDelegate:(id)0];
    object_dispose(delegate);
    objc_disposeClassPair(delegate_class);
    return completed;
}
#endif

__attribute__((objc_root_class))
@interface MaccompatNSWindowFixture
- (MaccompatObjcWord)runWindow;
@end

@implementation MaccompatNSWindowFixture
- (MaccompatObjcWord)runWindow
{
#ifdef MACCOMPAT_FIXTURE_GUEST_NSWINDOW
    const Class window_class = (Class)objc_getClass("NSWindow");
#ifdef MACCOMPAT_FIXTURE_APP_LOOP
    const CGRect rect = {{0, 0}, {MACCOMPAT_FIXTURE_WINDOW_WIDTH, MACCOMPAT_FIXTURE_WINDOW_HEIGHT}};
#else
    const CGRect rect = {{0, 0}, {MACCOMPAT_GUEST_NSWINDOW_WIDTH, MACCOMPAT_GUEST_NSWINDOW_HEIGHT}};
#endif
    NSWindow* allocated = [window_class alloc];
    if (!allocated)
    {
        return 0;
    }
    NSWindow* invalid = [allocated initWithContentRect:rect styleMask:3 backing:0 defer:1];
    if (invalid)
    {
        [invalid release];
        return 0;
    }
    CGRect fractional = rect;
    fractional.size.width += 0.5;
    invalid = [[window_class alloc] initWithContentRect:fractional styleMask:3 backing:2 defer:1];
    if (invalid)
    {
        [invalid release];
        return 0;
    }
    NSWindow* window = [[window_class alloc] initWithContentRect:rect
                                                       styleMask:3
                                                         backing:2
                                                           defer:1];
#else
    NSWindow* window = (NSWindow*)maccompat_fixture_nswindow_receiver();
#endif
    if (!window || !objc_getClass("NSWindow") || [window isVisible])
    {
        return 0;
    }
    [window orderFront:(id)0];
    [window orderFront:(id)0];
#ifdef MACCOMPAT_FIXTURE_APP_LOOP
    const MaccompatClass fixture_class = (MaccompatClass)objc_getClass("MaccompatNSWindowFixture");
    const int closed = class_addMethod(fixture_class, sel_registerName("keyDown:"),
                                       (MaccompatObjcImp)should_close, "c24@0:8@16") &&
                       run_application(window, self);
#else
    if (![window isVisible] ||
        maccompat_fixture_nswindow_wait_for_close() != MACCOMPAT_WINDOW_CLOSE_REQUESTED ||
        ![window isVisible])
    {
        return 0;
    }
    [window close];
    [window close];
    const int closed = ![window isVisible];
#endif
#ifdef MACCOMPAT_FIXTURE_GUEST_NSWINDOW
    [window release];
    NSWindow* replacement = [window_class alloc];
    const int freed = replacement != (id)0;
    [replacement release];
    return closed && freed;
#else
    return closed;
#endif
}
@end

int maccompat_fixture_window_run(void)
{
    const MaccompatClass cls = (MaccompatClass)objc_getClass("MaccompatNSWindowFixture");
    MaccompatNSWindowFixture* fixture = (MaccompatNSWindowFixture*)class_createInstance(cls, 0);
    if (!fixture)
    {
        return 0;
    }
    const MaccompatObjcWord result = [fixture runWindow];
    object_dispose((MaccompatObject)fixture);
    return result == 1;
}
