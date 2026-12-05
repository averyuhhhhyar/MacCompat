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
typedef void (*IMP)(void);

extern id objc_getClass(const char*);
extern Class objc_allocateClassPair(Class, const char*, __SIZE_TYPE__);
extern void objc_registerClassPair(Class);
extern void objc_disposeClassPair(Class);
extern id class_createInstance(Class, __SIZE_TYPE__);
extern id object_dispose(id);
extern signed char class_addMethod(Class, SEL, IMP, const char*);
extern SEL sel_registerName(const char*);
extern void CGContextSetRGBFillColor(CGContextRef, double, double, double, double);
extern void CGContextFillRect(CGContextRef, CGRect);

@interface NSApplication
+ (NSApplication*)sharedApplication;
- (void)run;
- (void)stop:(id)sender;
@end
extern NSApplication* NSApp;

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

@interface NSView
- (void)setNeedsDisplay:(signed char)flag;
@end

@interface NSGraphicsContext
+ (NSGraphicsContext*)currentContext;
- (CGContextRef)CGContext;
@end

@interface NSEvent
- (unsigned short)keyCode;
@end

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

static void key_down(NSView* view, SEL command, NSEvent* event)
{
    (void)command;
    if ([event keyCode] == 49)
    {
        space_pressed = 1;
        [view setNeedsDisplay:1];
    }
}

static void fill(CGContextRef context, double x, double y, unsigned rgb)
{
    CGContextSetRGBFillColor(context, ((rgb >> 16) & 255U) / 255.0, ((rgb >> 8) & 255U) / 255.0,
                             (rgb & 255U) / 255.0, 1);
    CGContextFillRect(context, (CGRect){{x, y}, {160, 100}});
}

static void draw_rect(id view, SEL command, CGRect rect)
{
    (void)view;
    (void)command;
    const Class graphics_class = (Class)objc_getClass("NSGraphicsContext");
    CGContextRef context = [[graphics_class currentContext] CGContext];
    if (!context || rect.size.width != 320 || rect.size.height != 200)
    {
        [NSApp stop:(id)0];
        return;
    }
    if (!space_pressed)
    {
        fill(context, 160, 100, 0x158f32U);
        fill(context, 0, 0, 0x174ac2U);
        fill(context, 160, 0, 0xe9b01cU);
    }
    fill(context, 0, 100, space_pressed ? 0x28cce1U : first_color);
    ++draws;
}

int main(int argc, const char** argv)
{
    const Class view_base = (Class)objc_getClass("NSView");
    NSApplication* application = [NSApplication sharedApplication];
    if (argc != 1 || !argv[0] || !application || NSApp != application || !view_base)
    {
        return 1;
    }
    const Class view_class = objc_allocateClassPair(view_base, "ColorView", 0);
    if (!view_class ||
        !class_addMethod(view_class, sel_registerName("drawRect:"), (IMP)draw_rect,
                         "v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16") ||
        !class_addMethod(view_class, sel_registerName("keyDown:"), (IMP)key_down, "v24@0:8@16"))
    {
        objc_disposeClassPair(view_class);
        return 2;
    }
    objc_registerClassPair(view_class);
    id view = class_createInstance(view_class, 0);
    id delegate = class_createInstance((Class)objc_getClass("WindowDelegate"), 0);
    NSWindow* window = [[NSWindow alloc] initWithContentRect:(CGRect) { {0, 0}, {320, 200} }
                                                   styleMask:3
                                                     backing:2
                                                       defer:1];
    [window setContentView:view];
    [window setDelegate:delegate];
    int status = 3;
    if (view && delegate && [window makeFirstResponder:view])
    {
        [window orderFront:(id)0];
        if ([window isVisible])
        {
            [NSApp run];
            status = draws == 2 && space_pressed && ![window isVisible] ? 0 : 4;
        }
    }
    [window release];
    object_dispose(delegate);
    object_dispose(view);
    objc_disposeClassPair(view_class);
    return status;
}
