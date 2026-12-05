// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_nswindow_fixture.h"
#include <logic_compat/gui/window.h>

extern MaccompatObject maccompat_fixture_nswindow_receiver(void);
extern int maccompat_fixture_nswindow_wait_for_close(void);
extern id objc_getClass(const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);
#ifdef MACCOMPAT_FIXTURE_APP_LOOP
#include "macho_window_fixture.h"

extern int maccompat_fixture_nswindow_post_close(void);
extern int maccompat_fixture_nswindow_verify_frame(int);
extern MaccompatClass objc_allocateClassPair(MaccompatClass, const char*, size_t);
extern void objc_registerClassPair(MaccompatClass);
extern void objc_disposeClassPair(MaccompatClass);
extern MaccompatSelector sel_registerName(const char*);
extern signed char class_addMethod(MaccompatClass, MaccompatSelector, MaccompatObjcImp,
                                   const char*);
#endif

@interface NSView
- (void)setNeedsDisplay:(signed char)flag;
- (void)drawRect:(CGRect)rect;
@end

@interface NSWindow
+ (instancetype)alloc;
- (instancetype)initWithContentRect:(CGRect)rect
                          styleMask:(unsigned long)style
                            backing:(unsigned long)backing
                              defer:(signed char)defer;
- (void)orderFront:(id)sender;
- (signed char)makeFirstResponder:(id)responder;
- (void)setDelegate:(id)delegate;
- (NSView*)contentView;
- (void)setContentView:(NSView*)view;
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

@interface NSGraphicsContext
+ (NSGraphicsContext*)currentContext;
- (CGContextRef)CGContext;
@end

static NSApplication* application;
static NSWindow* expected_window;
static Class graphics_class;
static NSGraphicsContext* last_graphics;
static int close_requests;
static int key_events;
static int draw_calls;
static int inside_key_down;
static int paint_ok;

static void fill_color(CGContextRef context, CGRect rect, unsigned rgb, double alpha)
{
    CGContextSetRGBFillColor(context, ((rgb >> 16) & 255U) / 255.0, ((rgb >> 8) & 255U) / 255.0,
                             (rgb & 255U) / 255.0, alpha);
    CGContextFillRect(context, rect);
}

static void draw_rect(MaccompatObject self, MaccompatSelector command, CGRect rect)
{
    (void)command;
    ++draw_calls;
    const int after_space = key_events == 1;
    last_graphics = [graphics_class currentContext];
    const CGContextRef context = [last_graphics CGContext];
    paint_ok = context && !inside_key_down &&
               self == (MaccompatObject)[expected_window contentView] &&
               draw_calls == 1 + after_space && rect.origin.x == 0 && rect.origin.y == 0 &&
               rect.size.width == MACCOMPAT_FIXTURE_WINDOW_WIDTH &&
               rect.size.height == MACCOMPAT_FIXTURE_WINDOW_HEIGHT;
    if (paint_ok)
    {
        const double half_width = rect.size.width / 2;
        const double half_height = rect.size.height / 2;
        const CGRect top_left = {{-7, half_height}, {half_width + 7, half_height + 3}};
        if (!after_space)
        {
            fill_color(context, (CGRect){{half_width, half_height}, {half_width, half_height}},
                       MACCOMPAT_FIXTURE_RGB_TOP_RIGHT, 1);
            fill_color(context, (CGRect){{0, 0}, {half_width, half_height}},
                       MACCOMPAT_FIXTURE_RGB_BOTTOM_LEFT, 1);
            fill_color(context, (CGRect){{half_width, 0}, {half_width, half_height}},
                       MACCOMPAT_FIXTURE_RGB_BOTTOM_RIGHT, 1);
            fill_color(context, top_left, 0xd82c32U, 1);
            // Red blends to 223 + 135/255, which the X11 oracle expects as 224.
            fill_color(context, top_left, 0xe71658U, 0.5);
        }
        else
        {
            fill_color(context, top_left, 0x0ee4f7U, 224 / 255.0);
        }
        fill_color(context, rect, 0xff00ffU, 0);
        CGContextSetRGBFillColor(context, 1, 0, 1, 1);
        CGContextFillRect(context, (CGRect){{0.5, 0}, rect.size});
        CGContextSetRGBFillColor(context, 1, 0, 1, 1.5);
        CGContextFillRect(context, rect);
    }
    if (!after_space || !paint_ok)
    {
        [application stop:expected_window];
    }
}

static void key_down(MaccompatObject self, MaccompatSelector command, MaccompatObject event)
{
    (void)command;
    NSEvent* key_event = (NSEvent*)event;
    if ([key_event type] == 10 && [key_event keyCode] == 0x31 && [expected_window isVisible] &&
        key_events == 0 && draw_calls == 1 && paint_ok)
    {
        key_events = 1;
        inside_key_down = 1;
        NSView* view = (NSView*)self;
        [view setNeedsDisplay:1];
        [view setNeedsDisplay:1];
        inside_key_down = 0;
    }
    else
    {
        key_events = -1;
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
    graphics_class = (Class)objc_getClass("NSGraphicsContext");
    application = [application_class sharedApplication];
    if (!application || application != [application_class sharedApplication] ||
        ![window isVisible] || !graphics_class || [graphics_class currentContext])
    {
        return 0;
    }
    const MaccompatClass view_class = (MaccompatClass)objc_getClass("NSView");
    if (!view_class)
    {
        return 0;
    }
    const MaccompatClass content_class =
        objc_allocateClassPair(view_class, "MaccompatContentView", 0);
    if (!content_class ||
        !class_addMethod(content_class, sel_registerName("windowShouldClose:"),
                         (MaccompatObjcImp)should_close, "c24@0:8@16") ||
        !class_addMethod(content_class, sel_registerName("keyDown:"), (MaccompatObjcImp)key_down,
                         "v24@0:8@16") ||
        !class_addMethod(content_class, sel_registerName("drawRect:"), (MaccompatObjcImp)draw_rect,
                         "v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16"))
    {
        objc_disposeClassPair(content_class);
        return 0;
    }
    objc_registerClassPair(content_class);
    NSView* const view = (NSView*)class_createInstance(content_class, 0);
    expected_window = window;
    [window setDelegate:view];
    [window setContentView:view];
    int completed = 0;
    if (view && [window contentView] == view && [window makeFirstResponder:view] &&
        ![window makeFirstResponder:incompatible_responder] && draw_calls == 0)
    {
        [application run];
        if (draw_calls == 1 && paint_ok && ![graphics_class currentContext] &&
            ![last_graphics CGContext] && maccompat_fixture_nswindow_verify_frame(0))
        {
            [application run];
        }
        [view setNeedsDisplay:1];
        [view setNeedsDisplay:0];
        if (key_events == 1 && draw_calls == 2 && paint_ok && ![graphics_class currentContext] &&
            ![last_graphics CGContext] && maccompat_fixture_nswindow_verify_frame(1) &&
            [window isVisible] && maccompat_fixture_nswindow_post_close())
        {
            [application run];
            if (close_requests == 1 && [window isVisible] &&
                maccompat_fixture_nswindow_post_close())
            {
                [application run];
                completed = close_requests == 2 && key_events == 1 && draw_calls == 2 && paint_ok &&
                            ![window isVisible];
            }
        }
    }
    [window setDelegate:(id)0];
    [window setContentView:(NSView*)0];
    object_dispose((MaccompatObject)view);
    objc_disposeClassPair(content_class);
    return completed && ![window contentView];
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
