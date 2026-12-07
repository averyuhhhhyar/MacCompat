// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
@end

@interface NSStoryboard : NSObject
+ (NSStoryboard*)mainStoryboard;
@end

@interface NSWindow : NSObject
- (id)contentView;
- (void)setContentView:(id)view;
- (id)contentViewController;
- (signed char)isVisible;
@end

@interface NSView : NSObject
- (NSView*)superview;
- (NSWindow*)window;
- (id)identifier;
@end

@interface NSString : NSObject
- (signed char)isEqualToString:(NSString*)string;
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

@interface SceneViewController : NSViewController
@end
@implementation SceneViewController
- (void)setSample:(NSView*)view
{
    connected = view;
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
    [window setContentView:loaded];
    exit([window contentView] == loaded && ![window contentViewController] ? 0 : 13);
}
@end

int main(int argc, const char** argv)
{
    int status = NSApplicationMain(argc, argv);
    return status && [NSStoryboard mainStoryboard] ? 14 : status;
}
