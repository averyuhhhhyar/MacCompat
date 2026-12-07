// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
@end

@interface NSWindow : NSObject
- (id)contentView;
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

extern int NSApplicationMain(int argc, const char** argv);
extern void exit(int status) __attribute__((noreturn));

static NSView* connected;
static NSView* loaded;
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
    loaded = [self view];
    if (!connected || [connected superview] != loaded ||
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
@end
@implementation SceneDelegate
- (void)applicationDidFinishLaunching:(id)notification
{
    (void)notification;
    exit(did_load == 1 && did_appear == 1 && [[loaded window] isVisible] ? 0 : 12);
}
@end

int main(int argc, const char** argv)
{
    return NSApplicationMain(argc, argv);
}
