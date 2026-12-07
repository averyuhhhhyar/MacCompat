// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
- (signed char)respondsToSelector:(SEL)selector;
@end

@interface NSStoryboard : NSObject
+ (NSStoryboard*)mainStoryboard;
@end

typedef struct
{
    double width, height;
} Size;

@interface NSWindow : NSObject
- (id)contentView;
- (void)setContentView:(id)view;
- (id)contentViewController;
- (signed char)isVisible;
- (void)setContentSize:(Size)size;
@end

@interface NSView : NSObject
- (NSView*)superview;
- (NSWindow*)window;
- (id)identifier;
@end

typedef struct
{
    double x, y;
} Point;

typedef struct
{
    Point origin;
    Size size;
} Rect;

@interface NSArray : NSObject
- (unsigned long)count;
@end

@interface NSView (Geometry)
- (signed char)isFlipped;
- (Rect)frame;
- (Rect)bounds;
- (Rect)visibleRect;
- (NSArray*)subviews;
@end

@interface NSTabViewItem : NSObject
- (NSView*)view;
@end

@interface NSTabView : NSView
- (Rect)contentRect;
- (NSTabViewItem*)selectedTabViewItem;
- (void)selectTabViewItemAtIndex:(long)index;
@end

@interface NSString : NSObject
- (signed char)isEqualToString:(NSString*)string;
@end

@interface SceneFlippedRoot : NSView
@end
@implementation SceneFlippedRoot
- (signed char)isFlipped
{
    return 1;
}
@end

@interface NSViewController : NSObject
- (NSView*)view;
- (void)viewDidLoad;
@end

@interface NSMenuItem : NSObject
- (void)setTag:(long)tag;
- (long)tag;
@end

@interface NSMenu : NSObject
- (NSMenuItem*)itemWithTitle:(NSString*)title;
@end

extern int NSApplicationMain(int argc, const char** argv);
extern void exit(int status) __attribute__((noreturn));

static NSView* connected;
static NSView* loaded;
static NSStoryboard* loading_board;
static unsigned did_load;
static unsigned did_appear;
static NSView* left;
static NSView* right;

@interface SceneViewController : NSViewController
@end
@implementation SceneViewController
- (void)setSample:(NSView*)view
{
    if (connected)
    {
        exit(15);
    }
    connected = view;
}
- (void)setLeft:(NSView*)view
{
    if (left)
    {
        exit(15);
    }
    left = view;
}
- (void)setRight:(NSView*)view
{
    if (right)
    {
        exit(15);
    }
    right = view;
}
- (void)viewDidLoad
{
    [super viewDidLoad];
    loading_board = [NSStoryboard mainStoryboard];
    loaded = [self view];
    if (!loading_board || !connected || [connected superview] != loaded ||
        ![[connected identifier] isEqualToString:@"nested-content"] || ++did_load != 1)
    {
        exit(11);
    }
}
- (void)viewDidAppear
{
    if ([loaded window] && loaded == [[loaded window] contentView] &&
        self == [[loaded window] contentViewController])
    {
        ++did_appear;
    }
}
@end

static void check_page(NSTabView* tabs, NSView* field, NSView* inactive)
{
    Rect tabFrame = [tabs frame], root = [loaded bounds];
    if (tabFrame.origin.x != 6 || tabFrame.origin.y != ([loaded isFlipped] ? 10 : 6) ||
        tabFrame.size.width != root.size.width - 12 ||
        tabFrame.size.height != root.size.height - 16)
    {
        exit(19);
    }
    NSView* page = [[tabs selectedTabViewItem] view];
    Rect bounds = [page bounds], frame = [field frame], visible = [field visibleRect];
    Rect content = [tabs contentRect], installed = [page frame];
    if (!field || !inactive || !page || [field superview] != page || [page superview] != tabs ||
        [inactive window] || content.origin.x != installed.origin.x ||
        content.origin.y != installed.origin.y || content.size.width != installed.size.width ||
        content.size.height != installed.size.height || [[tabs subviews] count] != 1 ||
        [[page subviews] count] != 1 || frame.origin.x != 9 || frame.origin.y != 9 ||
        frame.size.width != bounds.size.width - 18 ||
        frame.size.height != bounds.size.height - 22 || visible.size.width < 200 ||
        visible.size.height < 80)
    {
        exit(16);
    }
}

@interface SceneDelegate : NSObject
{
    __unsafe_unretained NSMenuItem* aboutMenuItem;
}
@property(nonatomic, strong) NSMenu* fixtureMenu;
@end
@implementation SceneDelegate
- (void)applicationDidFinishLaunching:(id)notification
{
    (void)notification;
    NSMenuItem* item = [self.fixtureMenu itemWithTitle:@"About Fixture"];
    if (!item || item != aboutMenuItem)
    {
        exit(15);
    }
    [aboutMenuItem setTag:73];
    if ([item tag] != 73)
    {
        exit(16);
    }
    NSWindow* window = [loaded window];
    if (did_load != 1 || did_appear != 1 || ![window isVisible] ||
        [NSStoryboard mainStoryboard] != loading_board)
    {
        exit(12);
    }
    if ([connected respondsToSelector:@selector(selectedTabViewItem)])
    {
        NSTabView* tabs = (NSTabView*)connected;
        check_page(tabs, right, left);
        [tabs selectTabViewItemAtIndex:0];
        check_page(tabs, left, right);
        double width = [left frame].size.width;
        [window setContentSize:(Size){390, 230}];
        check_page(tabs, left, right);
        if ([left frame].size.width <= width)
        {
            exit(18);
        }
        [tabs selectTabViewItemAtIndex:1];
        check_page(tabs, right, left);
        if (did_load != 1 || did_appear != 1)
        {
            exit(17);
        }
    }
    [window setContentView:loaded];
    exit([window contentView] == loaded && ![window contentViewController] ? 0 : 13);
}
@end

int main(int argc, const char** argv)
{
    int status = NSApplicationMain(argc, argv);
    return status && [NSStoryboard mainStoryboard] ? 14 : status;
}
