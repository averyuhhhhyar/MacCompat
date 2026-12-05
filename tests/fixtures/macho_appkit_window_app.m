// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free AppKit program for the GNUstep-backed runtime: one window whose
// content view draws four quadrants with CoreGraphics and repaints the
// upper-left one after Space. Closing the window ends the application. A
// failed check terminates with status 1 before anything is drawn.

typedef signed char BOOL;
#define nil ((id)0)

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

extern void CGContextSaveGState(CGContextRef);
extern void CGContextRestoreGState(CGContextRef);
extern void CGContextTranslateCTM(CGContextRef, double tx, double ty);
extern void CGContextScaleCTM(CGContextRef, double sx, double sy);
extern void CGContextClipToRect(CGContextRef, CGRect);
extern void CGContextSetRGBFillColor(CGContextRef, double, double, double, double);
extern void CGContextFillRect(CGContextRef, CGRect);
extern void exit(int) __attribute__((noreturn));

__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)alloc;
+ (instancetype)new;
- (instancetype)init;
@end

@interface NSNotification : NSObject
@end

@interface NSEvent : NSObject
- (unsigned short)keyCode;
@end

@interface NSGraphicsContext : NSObject
+ (NSGraphicsContext*)currentContext;
- (CGContextRef)CGContext;
@end

@interface NSResponder : NSObject
@end

@interface NSView : NSResponder
- (instancetype)initWithFrame:(CGRect)frame;
- (CGRect)bounds;
- (void)setNeedsDisplay:(BOOL)flag;
@end

@interface NSWindow : NSResponder
- (instancetype)initWithContentRect:(CGRect)rect
                          styleMask:(unsigned long)style
                            backing:(unsigned long)backing
                              defer:(BOOL)defer;
- (void)setContentView:(NSView*)view;
- (BOOL)makeFirstResponder:(NSResponder*)responder;
- (void)makeKeyAndOrderFront:(id)sender;
- (BOOL)isVisible;
@end

@interface NSApplication : NSResponder
+ (NSApplication*)sharedApplication;
- (void)setDelegate:(id)delegate;
- (void)run;
@end
extern NSApplication* NSApp;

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

// The ivars sit after NSView's, whose size the compiler does not know.
@interface ColorView : NSView
{
    unsigned long _guard;
    BOOL _spacePressed;
}
@end

@implementation ColorView
- (instancetype)initWithFrame:(CGRect)frame
{
    self = [super initWithFrame:frame];
    if (self)
    {
        _guard = 0x5a5a5a5a5a5a5a5aUL;
    }
    return self;
}

- (BOOL)acceptsFirstResponder
{
    return 1;
}

- (void)drawRect:(CGRect)rect
{
    CGContextRef context = [[NSGraphicsContext currentContext] CGContext];
    const CGRect bounds = [self bounds];
    if (!context || _guard != 0x5a5a5a5a5a5a5a5aUL || bounds.origin.x != 0 ||
        bounds.origin.y != 0 || bounds.size.width != 320 || bounds.size.height != 200 ||
        rect.size.width > 320 || rect.size.height > 200)
    {
        exit(1);
    }
    const CGSize quadrant = {160, 100};
    fill(context, 160, 100, quadrant, 0x008020U);
    set_fill_color(context, 0xe02145U, 1);
    CGContextSaveGState(context);
    set_fill_color(context, 0x2a9e44U, 0.5);
    CGContextSaveGState(context);
    fill(context, 0, 0, quadrant, 0x174ac2U);
    fill(context, 160, 0, quadrant, 0xe9b01cU);
    // The clipped half-alpha fill over #008020 is exactly #158f32: no channel
    // lands on a rounding tie, which renderers resolve differently.
    CGContextRestoreGState(context);
    CGContextFillRect(context, (CGRect){{160, 100}, {163, 105}});
    CGContextRestoreGState(context);
    CGContextFillRect(context, (CGRect){{0, 100}, quadrant});
    if (_spacePressed)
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
}

- (void)keyDown:(NSEvent*)event
{
    if ([event keyCode] == 49)
    {
        _spacePressed = 1;
        [self setNeedsDisplay:1];
    }
}
@end

@interface AppDelegate : NSObject
@property(nonatomic, strong) NSWindow* window;
@end

@implementation AppDelegate
- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    (void)notification;
    const CGRect frame = {{0, 0}, {320, 200}};
    // Titled and closable, buffered.
    self.window = [[NSWindow alloc] initWithContentRect:frame styleMask:3 backing:2 defer:0];
    ColorView* view = [[ColorView alloc] initWithFrame:frame];
    [self.window setContentView:view];
    [self.window makeKeyAndOrderFront:nil];
    if (![self.window makeFirstResponder:view] || ![self.window isVisible])
    {
        exit(1);
    }
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)application
{
    return application == NSApp;
}
@end

int main(void)
{
    @autoreleasepool
    {
        NSApplication* application = [NSApplication sharedApplication];
        AppDelegate* delegate = [AppDelegate new];
        [application setDelegate:delegate];
        [application run];
    }
    return 0;
}
