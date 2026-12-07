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

#ifndef MACCOMPAT_FROM_NIB
typedef struct CGPath* CGMutablePathRef;
typedef struct
{
    double a, b, c, d, tx, ty;
} CGAffineTransform;
extern CGMutablePathRef CGPathCreateMutable(void);
extern void CGPathRelease(const struct CGPath* path);
extern void CGPathMoveToPoint(CGMutablePathRef, const CGAffineTransform*, double, double);
extern void CGPathAddLineToPoint(CGMutablePathRef, const CGAffineTransform*, double, double);
extern void CGPathAddCurveToPoint(CGMutablePathRef, const CGAffineTransform*, double, double,
                                  double, double, double, double);
extern void CGPathCloseSubpath(CGMutablePathRef);
#endif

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

#ifndef MACCOMPAT_FROM_NIB
@interface NSNumber : NSObject
+ (NSNumber*)numberWithDouble:(double)value;
@end

@interface NSColor : NSObject
+ (NSColor*)whiteColor;
+ (NSColor*)blackColor;
- (const void*)CGColor;
@end

@interface CABasicAnimation : NSObject
+ (instancetype)animationWithKeyPath:(NSString*)path;
@property(retain) id fromValue;
@property(retain) id toValue;
@property double duration;
@end

@interface CALayer : NSObject
@property(nonatomic) float opacity;
- (void)addSublayer:(CALayer*)layer;
- (void)addAnimation:(CABasicAnimation*)animation forKey:(NSString*)key;
@end

@interface CAShapeLayer : CALayer
+ (instancetype)layer;
- (void)setPath:(const struct CGPath*)path;
- (void)setFillColor:(const void*)color;
- (void)setStrokeColor:(const void*)color;
- (void)setLineWidth:(double)width;
@end
#endif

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
#ifndef MACCOMPAT_FROM_NIB
- (CALayer*)layer;
#endif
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

#ifndef MACCOMPAT_FROM_NIB
typedef struct
{
    unsigned long location, length;
} NSRange;

@interface NSTextView : NSView
- (void)setString:(NSString*)string;
- (CGRect)firstRectForCharacterRange:(NSRange)range;
@end

@interface NSCell : NSObject
- (NSTextView*)setUpFieldEditorAttributes:(NSTextView*)editor;
@end

@interface NSTextField : NSView
@property long alignment;
- (NSCell*)cell;
@end

@interface AlignmentField : NSTextField
@property(nonatomic) long receivedAlignment;
@end

@implementation AlignmentField
- (void)setAlignment:(long)value
{
    self.receivedAlignment = value;
    [super setAlignment:value];
}

- (long)alignment
{
    return 10 + [super alignment];
}
@end

static void check_text_field_alignment(CGRect frame)
{
    AlignmentField* field = [[AlignmentField alloc] initWithFrame:frame];
    double glyphX[3];
    for (long value = 0; value <= 4; ++value)
    {
        field.alignment = value;
        if (field.receivedAlignment != value || field.alignment != 10 + value)
        {
            exit(36);
        }
        if (value <= 2)
        {
            NSTextView* editor = [[NSTextView alloc] initWithFrame:frame];
            editor = [[field cell] setUpFieldEditorAttributes:editor];
            [editor setString:[NSString stringWithUTF8String:"5"]];
            glyphX[value] = [editor firstRectForCharacterRange:(NSRange){0, 1}].origin.x;
        }
    }
    // Intel NSTextAlignment: left=0, right=1, center=2. A round trip alone
    // cannot detect a getter and setter that both use GNUstep's values.
    if (!(glyphX[0] < glyphX[2] && glyphX[2] < glyphX[1]))
    {
        exit(37);
    }
}
#endif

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
#ifndef MACCOMPAT_FROM_NIB
@property(nonatomic, strong) CAShapeLayer* clickOverlay;
#endif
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
    CABasicAnimation* fade =
        [CABasicAnimation animationWithKeyPath:[NSString stringWithUTF8String:"opacity"]];
    fade.fromValue = @1.0;
    fade.toValue = @0.0;
    fade.duration = 0.8;
    [self.clickOverlay addAnimation:fade forKey:[NSString stringWithUTF8String:"clickFade"]];
    fade.fromValue = @0.0;
    self.clickOverlay.opacity = 0;
    if (self.clickOverlay.opacity != 0)
    {
        exit(35);
    }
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
static void add_click_overlay(ColorView* view)
{
    CAShapeLayer* overlay = [CAShapeLayer layer];
    CGMutablePathRef path = CGPathCreateMutable();
    const CGAffineTransform position = {1, 0, 0, 1, 16, 136};
    CGPathMoveToPoint(path, &position, 0, 0);
    CGPathAddLineToPoint(path, &position, 32, 0);
    CGPathAddCurveToPoint(path, &position, 32, 8, 32, 24, 32, 32);
    CGPathAddLineToPoint(path, &position, 0, 32);
    CGPathCloseSubpath(path);
    [overlay setPath:path];
    // Mutating the original path must not add a stroke to the overlay.
    CGPathMoveToPoint(path, 0, 100, 100);
    CGPathAddLineToPoint(path, 0, 128, 128);
    CGPathRelease(path);
    [overlay setFillColor:[[NSColor whiteColor] CGColor]];
    [overlay setStrokeColor:[[NSColor blackColor] CGColor]];
    [overlay setLineWidth:2];
    [[view layer] addSublayer:overlay];
    view.clickOverlay = overlay;
}

@interface AppDelegate : NSObject
@property(nonatomic, strong) NSWindow* window;
@end

@implementation AppDelegate
- (void)applicationDidFinishLaunching:(NSNotification*)notification
{
    (void)notification;
    const CGRect frame = {{0, 0}, {320, 200}};
    check_text_field_alignment(frame);
    // Titled and closable, buffered.
    self.window = [[NSWindow alloc] initWithContentRect:frame styleMask:3 backing:2 defer:0];
    ColorView* view = [[ColorView alloc] initWithFrame:frame];
    add_click_overlay(view);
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
