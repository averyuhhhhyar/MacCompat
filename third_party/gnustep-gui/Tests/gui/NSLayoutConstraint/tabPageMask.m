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
  END_SET("mixed mask and constrained tab page geometry")
  return 0;
}
