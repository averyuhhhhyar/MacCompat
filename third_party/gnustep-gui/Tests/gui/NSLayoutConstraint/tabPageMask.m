/* SPDX-License-Identifier: LGPL-2.1-or-later */
#import "Testing.h"
#import <AppKit/AppKit.h>

static void inset(NSView *child, NSView *parent, CGFloat x, CGFloat y)
{
  [[[child leftAnchor] constraintEqualToAnchor: [parent leftAnchor] constant: x] setActive: YES];
  [[[child bottomAnchor] constraintEqualToAnchor: [parent bottomAnchor] constant: y] setActive: YES];
  [[[child rightAnchor] constraintEqualToAnchor: [parent rightAnchor] constant: -x] setActive: YES];
  [[[child topAnchor] constraintEqualToAnchor: [parent topAnchor] constant: -y] setActive: YES];
}

int main(void)
{
  START_SET("mixed mask and constrained tab page geometry")
  [NSApplication sharedApplication];
  NSWindow *window = AUTORELEASE([[NSWindow alloc]
    initWithContentRect: NSMakeRect(0, 0, 400, 300) styleMask: NSWindowStyleMaskBorderless
    backing: NSBackingStoreBuffered defer: NO]);
  NSView *root = [window contentView];
  NSTabView *tabs = AUTORELEASE([[NSTabView alloc] initWithFrame: NSMakeRect(40, 30, 320, 240)]);
  [tabs setTranslatesAutoresizingMaskIntoConstraints: NO];
  [root addSubview: tabs];
  inset(tabs, root, 40, 30);

  NSTabViewItem *item = AUTORELEASE([[NSTabViewItem alloc]
    initWithIdentifier: @"Mixed mask and constraint page"]);
  NSView *page = AUTORELEASE([[NSView alloc] initWithFrame: NSZeroRect]);
  [page setTranslatesAutoresizingMaskIntoConstraints: NO];
  [item setView: page];
  [tabs addTabViewItem: item];
  NSView *container = AUTORELEASE([[NSView alloc] initWithFrame: NSInsetRect([page bounds], 18, 11)]);
  [container setAutoresizingMask: NSViewWidthSizable | NSViewHeightSizable];
  [page addSubview: container];
  NSView *field = AUTORELEASE([[NSView alloc] initWithFrame: NSZeroRect]);
  [field setTranslatesAutoresizingMaskIntoConstraints: NO];
  [container addSubview: field];
  inset(field, container, 9, 7);
  [window layoutIfNeeded];
  PASS(NSEqualRects([field frame], NSInsetRect([container bounds], 9, 7)),
       "explicit constraints below a translated container use its local bounds");
  PASS(NSEqualRects([container frame], NSInsetRect([page bounds], 18, 11)),
       "the translated container is positioned relative to the page");

  [page setTranslatesAutoresizingMaskIntoConstraints: YES];
  [window setContentSize: NSMakeSize(480, 360)];
  [window layoutIfNeeded];
  PASS(NSEqualRects([page frame], [tabs contentRect]),
       "the translated page follows the resized flipped tab");
  PASS(NSEqualRects([field frame], NSInsetRect([container bounds], 9, 7)),
       "the field retains its inset after switching to mask translation");
  [page setTranslatesAutoresizingMaskIntoConstraints: NO];
  [window setContentSize: NSMakeSize(420, 330)];
  [window layoutIfNeeded];
  PASS(NSEqualRects([page frame], [tabs contentRect]),
       "switching back releases the generated mask equations");

  NSView *scaled = AUTORELEASE([[NSView alloc] initWithFrame: NSMakeRect(40, 30, 200, 120)]);
  [scaled setTranslatesAutoresizingMaskIntoConstraints: NO];
  [root addSubview: scaled];
  [[[scaled leftAnchor] constraintEqualToAnchor: [root leftAnchor] constant: 40] setActive: YES];
  [[[scaled bottomAnchor] constraintEqualToAnchor: [root bottomAnchor] constant: 30] setActive: YES];
  [[[scaled widthAnchor] constraintEqualToConstant: 200] setActive: YES];
  [[[scaled heightAnchor] constraintEqualToConstant: 120] setActive: YES];
  [scaled setBoundsSize: NSMakeSize(100, 40)];
  NSRect localFrame = NSMakeRect(20, 7, 60, 22);
  NSView *scaledChild = AUTORELEASE([[NSView alloc] initWithFrame: localFrame]);
  [scaledChild setAutoresizingMask: NSViewWidthSizable | NSViewMaxYMargin];
  [scaled addSubview: scaledChild];
  [window layoutIfNeeded];
  NSRect actual = [scaledChild frame];
  PASS(fabs(actual.origin.x - localFrame.origin.x) < 0.001 &&
       fabs(actual.origin.y - localFrame.origin.y) < 0.001 &&
       fabs(actual.size.width - localFrame.size.width) < 0.001 &&
       fabs(actual.size.height - localFrame.size.height) < 0.001,
       "fixed and flexible mask distances are measured in the scaled parent's bounds");
  [scaled setBoundsSize: NSMakeSize(200, 120)];
  [window layoutIfNeeded];
  PASS(NSEqualRects([scaledChild frame], NSMakeRect(20, 7, 160, 22)),
       "changing the scale preserves local margins and the fixed height");
  [scaled setBoundsSize: NSMakeSize(100, 40)];
  NSView *fixed = AUTORELEASE([[NSView alloc] initWithFrame: NSMakeRect(8, 9, 20, 12)]);
  [fixed setAutoresizingMask: NSViewMaxXMargin | NSViewMaxYMargin];
  [scaled addSubview: fixed];
  [window layoutIfNeeded];
  [scaled setFrameRotation: 90];
  [window layoutIfNeeded];
  NSRect projected = [scaled convertRect: [fixed frame] toView: root];
  PASS(fabs(projected.size.width - 20) < 0.001 && fabs(projected.size.height - 12) < 0.001,
       "a quarter turn does not apply a local scale to a different solver axis");
  [scaled setFrameRotation: 180];
  [window layoutIfNeeded];
  NSSize localSize = [fixed frame].size;
  PASS(fabs(localSize.width - 20) < 0.001 && fabs(localSize.height - 12) < 0.001,
       "reversing both axes preserves the fixed local size");
  [scaled setBoundsSize: NSMakeSize(20000, 60)];
  [window layoutIfNeeded];
  localSize = [fixed frame].size;
  PASS(fabs(localSize.width - 20) < 0.001 && fabs(localSize.height - 12) < 0.001,
       "an exact half turn at 0.01 by 2 scale keeps the fixed size in parent units");
  [scaled setBoundsSize: NSMakeSize(100, 40)];
  [scaled setFrameRotation: 135];
  [scaled scaleUnitSquareToSize: NSMakeSize(1e-10, 1e-10)];
  [window layoutIfNeeded];
  projected = [scaled convertRect: [fixed frame] toView: root];
  PASS(projected.size.width >= 19.999 && projected.size.height >= 11.999,
       "mixed axes at a tiny scale do not collapse the solver dimensions");
  [scaled setBoundsSize: NSMakeSize(2e11, 12)];
  [scaled setFrameRotation: 3e-8];
  [window layoutIfNeeded];
  projected = [scaled convertRect: [fixed frame] toView: root];
  PASS(projected.size.width >= 19.999 && projected.size.height >= 11.999,
       "mixing into the smaller axis of a nonuniform transform preserves the solver dimensions");
  END_SET("mixed mask and constrained tab page geometry")
  return 0;
}
