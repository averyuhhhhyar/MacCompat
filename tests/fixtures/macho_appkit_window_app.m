// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free AppKit program: one window whose content view draws four quadrants
// with CoreGraphics and repaints the upper-left one after Space. Closing the
// window ends the application. A failed check terminates with a nonzero
// status before anything is drawn.
//
// With MACCOMPAT_FROM_NIB the window, the view, the menu and the delegate come
// from the main nib written by the test, and Space reaches the view through a
// menu item's target and action.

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
+ (Class)class;
- (instancetype)init;
- (Class)class;
@end

@interface NSNotification : NSObject
@end

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
- (const char*)UTF8String;
@end
extern NSString* NSHomeDirectory(void);

@interface NSArray : NSObject
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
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

@class NSWindow;

@interface NSView : NSResponder
- (instancetype)initWithFrame:(CGRect)frame;
- (CGRect)bounds;
- (CGRect)frame;
- (void)setNeedsDisplay:(BOOL)flag;
- (NSView*)superview;
- (NSArray*)subviews;
- (NSView*)nextKeyView;
- (void)didAddSubview:(NSView*)subview;
- (NSWindow*)window;
@end

@interface QCView : NSView
- (BOOL)loadCompositionFromFile:(NSString*)path;
- (BOOL)startRendering;
- (BOOL)isRendering;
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
- (NSString*)title;
- (NSView*)contentView;
@end

@class NSMenu;

@interface NSMenuItem : NSObject
- (NSString*)title;
- (NSString*)keyEquivalent;
- (SEL)action;
- (id)target;
- (NSMenu*)submenu;
@end

@interface NSMenu : NSObject
- (BOOL)autoenablesItems;
- (long)numberOfItems;
- (NSMenuItem*)itemAtIndex:(long)index;
@end

@interface NSApplication : NSResponder
+ (NSApplication*)sharedApplication;
- (void)setDelegate:(id)delegate;
- (id)delegate;
- (NSMenu*)mainMenu;
- (BOOL)sendAction:(SEL)action to:(id)target from:(id)sender;
- (void)run;
@end
extern NSApplication* NSApp;
extern int NSApplicationMain(int argc, const char** argv);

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
@property(nonatomic) long awakened;
@property(nonatomic) BOOL decodedKeyView;
- (void)showSpacePressed;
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

- (void)showSpacePressed
{
    _spacePressed = 1;
    [self setNeedsDisplay:1];
}

- (void)awakeFromNib
{
    self.awakened += 1;
}

- (void)didAddSubview:(NSView*)subview
{
    [super didAddSubview:subview];
    if ([subview nextKeyView] == self)
    {
        self.decodedKeyView = 1;
    }
}

- (void)keyDown:(NSEvent*)event
{
    if ([event keyCode] != 49)
    {
        return;
    }
#ifdef MACCOMPAT_FROM_NIB
    NSMenuItem* recolor = [[[[NSApp mainMenu] itemAtIndex:0] submenu] itemAtIndex:0];
    if (![NSApp sendAction:[recolor action] to:[recolor target] from:recolor])
    {
        exit(30);
    }
#else
    [self showSpacePressed];
#endif
}
@end

#ifdef MACCOMPAT_FROM_NIB
static BOOL same(NSString* text, const char* expected)
{
    const char* actual = [text UTF8String];
    if (!actual)
    {
        return 0;
    }
    while (*actual && *actual == *expected)
    {
        ++actual;
        ++expected;
    }
    return *actual == *expected;
}

@interface AppDelegate : NSObject
@property(nonatomic, strong) NSWindow* window;
@property(nonatomic, strong) ColorView* colorView;
@property(nonatomic, strong) QCView* compositionView;
@property(nonatomic) long awakenedWithOutlets;
- (void)recolor:(id)sender;
@end

@implementation AppDelegate
- (void)awakeFromNib
{
    // Outlets are connected before any object is awakened.
    if (self.window && self.colorView && [NSApp delegate] == self)
    {
        self.awakenedWithOutlets += 1;
    }
}

- (void)recolor:(id)sender
{
    NSMenuItem* recolor = [[[[NSApp mainMenu] itemAtIndex:0] submenu] itemAtIndex:0];
    if (sender != recolor || _cmd != @selector(recolor:))
    {
        exit(31);
    }
    [self.colorView showSpacePressed];
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    (void)notification;
    if (self.awakenedWithOutlets != 1 || self.colorView.awakened != 1)
    {
        exit(20);
    }
    if (![self.window isVisible] || !same([self.window title], "Window from a nib") ||
        [self.colorView window] != self.window ||
        [self.colorView superview] != [self.window contentView])
    {
        exit(21);
    }
    NSMenu* bar = [NSApp mainMenu];
    if ([bar numberOfItems] != 1 || !same([[bar itemAtIndex:0] title], "Fixture"))
    {
        exit(22);
    }
    NSMenu* application = [[bar itemAtIndex:0] submenu];
    if ([application numberOfItems] != 2 || [application autoenablesItems] ||
        ![bar autoenablesItems])
    {
        exit(26);
    }
    // The inner view was decoded while its superview was, and names it.
    NSArray* inner = [self.colorView subviews];
    if ([inner count] != 1 || !self.colorView.decodedKeyView ||
        [[inner objectAtIndex:0] superview] != self.colorView)
    {
        exit(27);
    }
    QCView* composition = self.compositionView;
    if (composition != [inner objectAtIndex:0] || [composition class] != [QCView class] ||
        [composition window] != self.window)
    {
        exit(33);
    }
    const CGRect frame = [composition frame];
    if (frame.origin.x != 8 || frame.origin.y != 8 || frame.size.width != 16 ||
        frame.size.height != 16 || [composition isRendering] ||
        [composition loadCompositionFromFile:[NSString stringWithUTF8String:"fixture.qtz"]] ||
        [composition startRendering] || [composition isRendering])
    {
        exit(34);
    }
    NSMenuItem* recolor = [application itemAtIndex:0];
    NSMenuItem* quit = [application itemAtIndex:1];
    if (!same([recolor title], "Recolor") || !same([recolor keyEquivalent], "r") ||
        [recolor target] != self || [recolor action] != @selector(recolor:))
    {
        exit(23);
    }
    if (!same([quit title], "Quit Fixture") || !same([quit keyEquivalent], "q") ||
        [quit target] != nil || [quit action] != @selector(terminate:))
    {
        exit(24);
    }
    if (![self.window makeFirstResponder:self.colorView])
    {
        exit(25);
    }
}

#else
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

#endif
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)application
{
    return application == NSApp;
}
@end

#ifdef MACCOMPAT_FROM_NIB
int main(int argc, const char** argv)
{
    const char* home = [NSHomeDirectory() UTF8String];
    if (!home || home[0] != '/' || !same([NSString stringWithUTF8String:"Cocoa"], "Cocoa"))
    {
        return 32;
    }
    return NSApplicationMain(argc, argv);
}
#else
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
#endif
