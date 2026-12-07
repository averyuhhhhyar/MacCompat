#import "Testing.h"
#import <AppKit/AppKit.h>

@interface CenteredTabs : NSTabView
{
@public
  NSRect tipRect;
}
@end
@implementation CenteredTabs
- (BOOL) _gsUsesCenteredTabStrip
{
  return YES;
}
- (NSToolTipTag) addToolTipRect: (NSRect)rect owner: (id)owner userData: (void *)data
{
  tipRect = rect;
  return [super addToolTipRect: rect owner: owner userData: data];
}
- (void) removeAllToolTips
{
  tipRect = NSZeroRect;
  [super removeAllToolTips];
}
@end

@interface RecordingTab : NSTabViewItem
{
@public
  NSRect labelRect;
}
@end
@implementation RecordingTab
- (void) drawLabel: (BOOL)truncate inRect: (NSRect)rect
{
  labelRect = rect;
  [super drawLabel: truncate inRect: rect];
}
@end

static RecordingTab *addItem(NSTabView *tabs, NSString *name)
{
  RecordingTab *item = AUTORELEASE([[RecordingTab alloc] initWithIdentifier: name]);
  [item setLabel: name];
  [tabs addTabViewItem: item];
  return item;
}

static BOOL labelIsHittable(NSTabView *tabs, RecordingTab *item)
{
  NSRect rect = item->labelRect;
  return NSContainsRect([tabs visibleRect], rect)
    && NSWidth(rect) >= [item sizeOfLabel: NO].width
    && NSHeight(rect) >= [item sizeOfLabel: NO].height
    && [tabs tabViewItemAtPoint: NSMakePoint(NSMinX(rect) + 1, NSMidY(rect))] == item
    && [tabs tabViewItemAtPoint: NSMakePoint(NSMaxX(rect) - 1, NSMidY(rect))] == item;
}

int main(void)
{
  NSAutoreleasePool *pool = [NSAutoreleasePool new];
  [NSApplication sharedApplication];
  START_SET("Centered tab strip")
  NSWindow *window = AUTORELEASE([[NSWindow alloc]
    initWithContentRect: NSMakeRect(100, 100, 360, 180)
              styleMask: NSBorderlessWindowMask backing: NSBackingStoreBuffered defer: NO]);
  NSClipView *clip = AUTORELEASE([[NSClipView alloc] initWithFrame: [[window contentView] bounds]]);
  [window setContentView: clip];
  CenteredTabs *tabs = AUTORELEASE([[CenteredTabs alloc] initWithFrame: NSMakeRect(0, 0, 420, 180)]);
  RecordingTab *first = addItem(tabs, @"Project Overview");
  [first setToolTip: @"Overview information"];
  RecordingTab *second = addItem(tabs, @"Item Details");
  [clip setDocumentView: tabs];
  [window orderFront: nil];
  [tabs display];
  NSRect initial = first->labelRect;
  PASS(labelIsHittable(tabs, first) && labelIsHittable(tabs, second),
       "the entire drawn width of each label inside a clipped tab is hittable");
  PASS(fabs(NSMidX(NSUnionRect(initial, second->labelRect)) - NSMidX([tabs bounds])) < 1,
       "the drawn strip is centered in the tab's bounds");
  [clip scrollToPoint: NSMakePoint(42, 0)];
  [tabs display];
  PASS(NSMinX([tabs visibleRect]) == 42 && NSEqualRects(initial, first->labelRect),
       "scrolling the clip does not reposition the strip within its document");
  [tabs setFrameSize: NSMakeSize(500, 180)];
  [tabs display];
  PASS(NSMinX(first->labelRect) == NSMinX(initial) + 40
       && labelIsHittable(tabs, first) && labelIsHittable(tabs, second),
       "resize moves both drawn labels and hit targets with the bounds midpoint");
  NSRect fullSegment = [first _tabRect];
  [clip setFrameSize: NSMakeSize(170, 150)];
  [clip scrollToPoint: NSMakePoint(NSMidX(fullSegment), 0)];
  [tabs display];
  PASS(NSMinX([tabs visibleRect]) > NSMinX(fullSegment)
       && NSEqualRects(tabs->tipRect, NSIntersectionRect([tabs visibleRect], fullSegment))
       && NSEqualRects(tabs->tipRect, [first _tabRect])
       && ![tabs tabViewItemAtPoint: NSMakePoint(NSMinX(fullSegment) + 1, NSMidY(fullSegment))],
       "a clipped segment offers tooltips and hits only in its visible area");
  [clip setFrameSize: NSMakeSize(360, 180)];
  [clip scrollToPoint: NSZeroPoint];

  NSTabView *native = AUTORELEASE([[NSTabView alloc] initWithFrame: [tabs frame]]);
  RecordingTab *ordinary = addItem(native, @"Project Overview");
  addItem(native, @"Item Details");
  [clip setDocumentView: native];
  [native display];
  PASS(NSMinX(ordinary->labelRect) < NSMinX(initial)
       && NSEqualRects(ordinary->labelRect, [ordinary _tabRect]),
       "ordinary top tabs retain the theme's leading placement and hit rect");
  [native setTabViewType: NSBottomTabsBezelBorder];
  [native display];
  NSRect nativeBottom = ordinary->labelRect;
  [tabs setTabViewType: NSBottomTabsBezelBorder];
  [clip setDocumentView: tabs];
  [tabs display];
  PASS(NSEqualRects(nativeBottom, first->labelRect) && NSEqualRects(nativeBottom, [first _tabRect]),
       "bottom tabs use the native theme placement and hit rect");
  [tabs setTabViewType: NSNoTabsBezelBorder];
  [tabs display];
  PASS(NSIsEmptyRect(tabs->tipRect) && NSIsEmptyRect([first _tabRect]),
       "hiding the strip clears both tooltip and hit rectangles");
  [tabs setTabViewType: NSTopTabsBezelBorder];
  RecordingTab *timeline = addItem(tabs, @"Project Timeline");
  addItem(tabs, @"Resource Library");
  addItem(tabs, @"Export Settings");
  [tabs setAllowsTruncatedLabels: YES];
  [tabs setFrameSize: NSMakeSize(180, 150)];
  [tabs display];
  BOOL reachable = YES;
  for (RecordingTab *item in [tabs tabViewItems])
    {
      NSRect segment = [item _tabRect];
      if (!NSContainsRect([tabs visibleRect], segment)
          || NSIsEmptyRect(item->labelRect)
          || NSWidth(item->labelRect) >= [item sizeOfLabel: NO].width
          || [tabs tabViewItemAtPoint: NSMakePoint(NSMidX(segment), NSMidY(segment))] != item)
        reachable = NO;
    }
  PASS(reachable, "every tab has a visible label and a hit target after narrowing the strip");
  [first setLabel: @"I"];
  [second setLabel: @"Two"];
  [tabs display];
  PASS(NSWidth(first->labelRect) == [first sizeOfLabel: NO].width
       && NSWidth(second->labelRect) == [second sizeOfLabel: NO].width
       && NSWidth(timeline->labelRect) < [timeline sizeOfLabel: NO].width,
       "fitting a mixed-width strip truncates the long label but neither short label");
  PASS(labelIsHittable(tabs, first) && labelIsHittable(tabs, second)
       && fabs(NSMaxX([[[tabs tabViewItems] lastObject] _tabRect]) - NSMaxX([tabs bounds])) < 0.01,
       "short labels remain hittable and the fitted strip ends at the right edge");
  [tabs setAllowsTruncatedLabels: NO];
  [tabs display];
  PASS(NSWidth(first->labelRect) == [first sizeOfLabel: NO].width
       && NSContainsRect([tabs visibleRect], first->labelRect),
       "untruncated overflow retains the full first label at the leading edge");
  END_SET("Centered tab strip")
  [pool drain];
  return 0;
}
