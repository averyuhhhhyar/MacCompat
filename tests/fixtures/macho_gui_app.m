// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef MACCOMPAT_COLOR_INITIALIZERS
#include "macho_initializer_fixture.h"
#endif

// SDK-free declarations for the standard imports used by this standalone app.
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
typedef struct CGContext* CGContextRef;

extern id objc_getClass(const char*);
#ifdef MACCOMPAT_COLOR_POOLS
extern id objc_autorelease(id object);
extern void objc_storeStrong(id* slot, id object);
extern id objc_storeWeak(id* slot, id object);
extern void objc_copyWeak(id* destination, id* source);
extern void objc_moveWeak(id* destination, id* source);
extern void objc_destroyWeak(id* slot);
#endif
extern id class_createInstance(Class, __SIZE_TYPE__);
extern id object_dispose(id);
extern void CGContextSaveGState(CGContextRef);
extern void CGContextRestoreGState(CGContextRef);
extern void CGContextTranslateCTM(CGContextRef, double tx, double ty);
extern void CGContextScaleCTM(CGContextRef, double sx, double sy);
extern void CGContextClipToRect(CGContextRef, CGRect);
extern void CGContextSetRGBFillColor(CGContextRef, double, double, double, double);
extern void CGContextFillRect(CGContextRef, CGRect);
#ifdef MACCOMPAT_COLOR_LIBSYSTEM
extern int getpid(void);
#endif

@interface NSApplication
+ (NSApplication*)sharedApplication;
- (void)run;
- (void)stop:(id)sender;
@end
extern NSApplication* NSApp;
#ifdef MACCOMPAT_COLOR_BUNDLE
extern int NSApplicationMain(int, const char**);
extern Class objc_allocateClassPair(Class, const char*, __SIZE_TYPE__);
extern void objc_registerClassPair(Class);
extern signed char class_addMethod(Class, SEL, void (*)(void), const char*);
#endif

@interface NSWindow
+ (instancetype)alloc;
- (instancetype)initWithContentRect:(CGRect)rect
                          styleMask:(unsigned long)style
                            backing:(unsigned long)backing
                              defer:(signed char)defer;
- (void)setContentView:(id)view;
- (signed char)makeFirstResponder:(id)view;
- (void)setDelegate:(id)delegate;
- (void)orderFront:(id)sender;
- (signed char)isVisible;
- (void)release;
@end

__attribute__((objc_root_class))
@interface NSView
- (CGRect)bounds;
- (void)setNeedsDisplay:(signed char)flag;
@end

@interface NSGraphicsContext
+ (NSGraphicsContext*)currentContext;
- (CGContextRef)CGContext;
@end

@interface NSEvent
- (unsigned short)keyCode;
@end

#ifdef MACCOMPAT_COLOR_POOLS
static id retained_event;
static id weak_event;
#endif

__attribute__((objc_root_class))
@interface WindowDelegate
- (signed char)windowShouldClose:(NSWindow*)window;
@end

@implementation WindowDelegate
- (signed char)windowShouldClose:(NSWindow*)window
{
    [NSApp stop:window];
    return 1;
}
@end

static int space_pressed;
static unsigned draws;
static id view;

#ifdef MACCOMPAT_COLOR_INITIALIZERS
extern unsigned maccompat_fixture_initial_color;
static unsigned first_color;

MACCOMPAT_FIXTURE_INITIALIZER(initialize_first_color)
{
    if (argc == 1 && argv && argv[0] && *argv[0] && !argv[1] && envp && !*envp && apple &&
        !*apple && !vars && objc_getClass("WindowDelegate"))
    {
        first_color = maccompat_fixture_initial_color;
    }
}
#ifdef MACCOMPAT_COLOR_INVALID_PLAN
static unsigned* const invalid_initializer
    __attribute__((used, section("__DATA,__bad_init,mod_init_funcs"))) = &first_color;
#endif
#else
static const unsigned first_color = 0xe02145U;
#endif

static void set_fill_color(CGContextRef context, unsigned rgb, double alpha)
{
    CGContextSetRGBFillColor(context, ((rgb >> 16) & 255U) / 255.0, ((rgb >> 8) & 255U) / 255.0,
                             (rgb & 255U) / 255.0, alpha);
}

static void fill(CGContextRef context, double x, double y, CGSize size, unsigned rgb)
{
    set_fill_color(context, rgb, 1);
    CGContextFillRect(context, (CGRect){{x, y}, size});
}

@interface ColorView : NSView
- (void)drawRect:(CGRect)rect;
- (void)keyDown:(NSEvent*)event;
@end

@implementation ColorView
- (void)drawRect:(CGRect)rect
{
    const Class graphics_class = (Class)objc_getClass("NSGraphicsContext");
    CGContextRef context = [[graphics_class currentContext] CGContext];
    const CGRect bounds = [super bounds];
    const CGRect overridden = [view bounds];
#ifdef MACCOMPAT_COLOR_POOLS
    if (space_pressed)
    {
        if (!retained_event || weak_event != retained_event || [retained_event keyCode] != 49)
        {
            [NSApp stop:(id)0];
            return;
        }
        id copy;
        id moved;
        objc_copyWeak(&copy, &weak_event);
        objc_moveWeak(&moved, &copy);
        const int transferred = !copy && moved == retained_event;
        objc_storeStrong(&retained_event, (id)0);
        const int cleared = !moved && !weak_event;
        objc_destroyWeak(&moved);
        if (!transferred || !cleared)
        {
            [NSApp stop:(id)0];
            return;
        }
    }
#endif
    if (!context || rect.size.width != 320 || rect.size.height != 200 ||
        bounds.origin.x != rect.origin.x || bounds.origin.y != rect.origin.y ||
        bounds.size.width != rect.size.width || bounds.size.height != rect.size.height ||
        overridden.origin.x != -7.5 || overridden.origin.y != 11.25 ||
        overridden.size.width != 43.5 || overridden.size.height != 65.75)
    {
        [NSApp stop:(id)0];
        return;
    }
    const CGSize quadrant = {160, 100};
    if (space_pressed)
    {
        set_fill_color(context, 0x28cce1U, 1);
        CGContextSaveGState(context);
        CGContextTranslateCTM(context, 20, 60);
        // The left 80 device columns must stay fixed across the inner CTM changes.
        CGContextClipToRect(context, (CGRect){{-20, -60}, {80, 200}});
        CGContextSaveGState(context);
        CGContextScaleCTM(context, 4, 5);
        CGContextTranslateCTM(context, -10, -8);
        // Device (4x - 20, 5y + 20): clip to the top 50 rows, then fill the whole window.
        CGContextClipToRect(context, (CGRect){{0, 26}, {85, 10}});
        CGContextFillRect(context, (CGRect){{5, -4}, {80, 40}});
        CGContextRestoreGState(context);
        CGContextFillRect(context, (CGRect){{-20, 40}, {320, 50}});
        CGContextRestoreGState(context);
        CGContextFillRect(context, (CGRect){{80, 100}, {80, 100}});
    }
    else
    {
        fill(context, 160, 100, quadrant, 0x008020U);
        set_fill_color(context, first_color, 1);
        CGContextSaveGState(context);
        set_fill_color(context, 0x299d43U, 0.5);
        CGContextSaveGState(context);
        fill(context, 0, 0, quadrant, 0x174ac2U);
        fill(context, 160, 0, quadrant, 0xe9b01cU);

        // The clipped half-alpha fill over #008020 rounds to the expected #158f32.
        CGContextRestoreGState(context);
        CGContextFillRect(context, (CGRect){{160, 100}, {163, 105}});
        CGContextRestoreGState(context);
        CGContextFillRect(context, (CGRect){{0, 100}, quadrant});
    }
#ifdef MACCOMPAT_COLOR_LIBSYSTEM
    const int pid = getpid();
    if (pid <= 0)
    {
        [NSApp stop:(id)0];
        return;
    }
    const unsigned word = (unsigned)pid;
    const CGSize pixel = {1, 1};
    fill(context, 0, 0, pixel, word & 0xffffU);
    fill(context, 1, 0, pixel, word >> 16);
#endif
    ++draws;
}

- (void)keyDown:(NSEvent*)event
{
    if ([event keyCode] == 49)
    {
#ifdef MACCOMPAT_COLOR_POOLS
        objc_storeStrong(&retained_event, event);
        objc_storeWeak(&weak_event, event);
#endif
        space_pressed = 1;
        [super setNeedsDisplay:1];
    }
}

- (CGRect)bounds
{
    if (self != view || _cmd != @selector(bounds))
    {
        return (CGRect){{0, 0}, {0, 0}};
    }
    return (CGRect){{-7.5, 11.25}, {43.5, 65.75}};
}
@end

static id delegate;
static NSWindow* window;

static int open_window(void)
{
    const Class view_class = (Class)objc_getClass("ColorView");
    view = class_createInstance(view_class, 0);
    delegate = class_createInstance((Class)objc_getClass("WindowDelegate"), 0);
    window = [[NSWindow alloc] initWithContentRect:(CGRect) { {0, 0}, {320, 200} }
                                         styleMask:3
                                           backing:2
                                             defer:1];
    [window setContentView:view];
    [window setDelegate:delegate];
    if (!view || !delegate || ![window makeFirstResponder:view])
    {
        return 0;
    }
    [window orderFront:(id)0];
    return [window isVisible];
}

#ifdef MACCOMPAT_COLOR_BUNDLE
static int singleton_was_nil;

static void finish_launching(NSApplication* self, SEL selector)
{
    if (singleton_was_nil && selector == @selector(finishLaunching) && self && self == NSApp &&
        self == [NSApplication sharedApplication] && !window && open_window())
    {
        return;
    }
    [self stop:(id)0];
}
#endif

int main(int argc, const char** argv)
{
    if (argc != 1 || !argv || !argv[0])
    {
        return 1;
    }
#ifdef MACCOMPAT_COLOR_BUNDLE
    Class base = (Class)objc_getClass("NSApplication");
    Class principal = objc_allocateClassPair(base, "ColorApplication", 0);
    if (!base || !principal ||
        !class_addMethod(principal, @selector(finishLaunching), (void (*)(void))finish_launching,
                         "v16@0:8"))
    {
        return 1;
    }
    objc_registerClassPair(principal);
    // A configured bundle publishes NSApp when NSApplicationMain selects
    // the principal, not while the launcher registers the base class.
    singleton_was_nil = NSApp == (id)0;
    // The configured AppKit entry terminates the process. A missing host
    // bridge returns an error; returning a successful result is a regression.
    const int result = NSApplicationMain(argc, argv);
    return result ? result : 5;
#else
    NSApplication* application = [NSApplication sharedApplication];
    if (!application || NSApp != application)
    {
        return 1;
    }
    int status = 3;
    if (open_window())
    {
        [NSApp run];
        status = 0;
    }
    if (!status && (draws != 2 || !space_pressed || [window isVisible]))
    {
        status = 4;
    }
#ifdef MACCOMPAT_COLOR_POOLS
    objc_storeStrong(&retained_event, (id)0);
    @autoreleasepool
    {
        id queued = objc_autorelease(window);
        NSWindow* early = [NSWindow alloc];
        if (queued != window || early)
        {
            status = 6;
        }
        [early release];
    }
    NSWindow* replacement = [NSWindow alloc];
    if (!replacement)
    {
        status = 7;
    }
    [replacement release];
#else
    [window release];
#endif
    object_dispose(delegate);
    object_dispose(view);
    return status;
#endif
}
