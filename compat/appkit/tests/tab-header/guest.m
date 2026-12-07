// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct
{
    double x, y;
} Point;
typedef struct
{
    double width, height;
} Size;
typedef struct
{
    Point origin;
    Size size;
} Rect;

__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
@end

@interface NSEvent : NSObject
+ (id)mouseEventWithType:(unsigned long)type
                location:(Point)point
           modifierFlags:(unsigned long)flags
               timestamp:(double)time
            windowNumber:(long)window
                 context:(id)context
             eventNumber:(long)number
              clickCount:(long)count
                pressure:(float)pressure;
@end

@interface NSWindow : NSObject
- (void)display;
- (void)setContentSize:(Size)size;
- (long)windowNumber;
- (void)sendEvent:(id)event;
@end

@interface NSTabView : NSObject
- (Rect)bounds;
- (Rect)contentRect;
- (Rect)visibleRect;
- (NSWindow*)window;
- (Point)convertPoint:(Point)point toView:(id)view;
- (id)tabViewItemAtIndex:(long)index;
- (id)tabViewItemAtPoint:(Point)point;
- (id)selectedTabViewItem;
- (void)setTabViewType:(unsigned int)type;
@end

@interface NSViewController : NSObject
@end

static NSTabView* tabs;

@interface SceneViewController : NSViewController
@end
@implementation SceneViewController
- (void)setSample:(NSTabView*)view
{
    tabs = view;
}
- (void)setLeft:(id)left
{
    (void)left;
}
- (void)setRight:(id)right
{
    (void)right;
}
@end

extern Class objc_getClass(const char*);
extern void exit(int) __attribute__((noreturn));

static void click(Point point)
{
    NSWindow* window = [tabs window];
    Point location = [tabs convertPoint:point toView:(id)0];
    for (unsigned int type = 1; type <= 2; ++type) // left down, left up
    {
        id event = [objc_getClass("NSEvent") mouseEventWithType:type
                                                       location:location
                                                  modifierFlags:0
                                                      timestamp:0
                                                   windowNumber:[window windowNumber]
                                                        context:(id)0
                                                    eventNumber:1
                                                     clickCount:1
                                                       pressure:1];
        [window sendEvent:event];
    }
}

static Point exercise_strip(void)
{
    [[tabs window] display];
    Rect bounds = [tabs bounds];
    Rect visible = [tabs visibleRect];
    double middle = bounds.origin.x + bounds.size.width / 2;
    id left = [tabs tabViewItemAtIndex:0];
    id right = [tabs tabViewItemAtIndex:1];
    for (double y = visible.origin.y; y < [tabs contentRect].origin.y; ++y)
    {
        double first = -1, last = -1, split = -1;
        for (double x = visible.origin.x; x < visible.origin.x + visible.size.width; ++x)
        {
            id hit = [tabs tabViewItemAtPoint:(Point){x, y}];
            if (hit == left && first < 0)
            {
                first = x;
            }
            if (hit == right)
            {
                if (split < 0)
                {
                    split = x;
                }
                last = x;
            }
        }
        if (first < 0 || split < 0)
        {
            continue;
        }
        if (__builtin_fabs((first + last + 1) / 2 - middle) > 1 || first <= visible.origin.x ||
            last + 1 >= visible.origin.x + visible.size.width)
        {
            exit(21);
        }
        Point firstTab = {(first + split) / 2, y + 1};
        Point lastTab = {(split + last) / 2, y + 1};
        click(firstTab);
        if ([tabs selectedTabViewItem] != left)
        {
            exit(22);
        }
        click(lastTab);
        if ([tabs selectedTabViewItem] != right)
        {
            exit(23);
        }
        Point outside = {first - 1, y + 1};
        click(outside);
        if ([tabs tabViewItemAtPoint:outside] || [tabs selectedTabViewItem] != right)
        {
            exit(27);
        }
        return lastTab;
    }
    exit(24);
}

@interface SceneDelegate : NSObject
// The shared scene can also connect its menu and its About item.
@property(nonatomic, strong) id fixtureMenu;
@property(nonatomic, strong) id aboutMenuItem;
@end
@implementation SceneDelegate
- (void)applicationDidFinishLaunching:(id)notification
{
    (void)notification;
    if (!tabs || ![tabs window])
    {
        exit(20);
    }
    Point previous = exercise_strip();
    [[tabs window] setContentSize:(Size){660, 240}];
    Point current = exercise_strip();
    if (current.x <= previous.x || [tabs tabViewItemAtPoint:previous])
    {
        exit(25);
    }
    [tabs setTabViewType:6]; // NSNoTabsNoBorder
    [[tabs window] display];
    if ([tabs tabViewItemAtPoint:current])
    {
        exit(26);
    }
    exit(0);
}
@end

extern int NSApplicationMain(int, const char**);
int main(int argc, const char** argv)
{
    return NSApplicationMain(argc, argv);
}
