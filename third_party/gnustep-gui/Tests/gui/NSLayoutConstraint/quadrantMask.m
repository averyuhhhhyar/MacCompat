/* SPDX-License-Identifier: LGPL-2.1-or-later */
#import "Testing.h"
#import <AppKit/AppKit.h>

static NSSize contentVector(NSView *parent, NSView *content, NSSize vector)
{
  return [[content _matrixFromWindow] transformSize:
    [[parent _matrixToWindow] transformSize: vector]];
}

static NSView *hit(NSView *content, NSPoint point)
{
  return [content hitTest: [content convertPoint: point toView: [content superview]]];
}

int main(void)
{
  START_SET("fixed mask dimensions below rotated bounds")
  [NSApplication sharedApplication];
  NSWindow *window = AUTORELEASE([[NSWindow alloc]
    initWithContentRect: NSMakeRect(0, 0, 400, 300) styleMask: NSWindowStyleMaskBorderless
    backing: NSBackingStoreBuffered defer: NO]);
  [window setTitle: @"Quadrant mask resize"];
  NSView *content = [window contentView];
  NSView *parent = AUTORELEASE([[NSView alloc] initWithFrame: NSMakeRect(160, 150, 200, 120)]);
  [parent setTranslatesAutoresizingMaskIntoConstraints: NO];
  [content addSubview: parent];
  [[[parent rightAnchor] constraintEqualToAnchor: [content rightAnchor] constant: -40] setActive: YES];
  [[[parent topAnchor] constraintEqualToAnchor: [content topAnchor] constant: -30] setActive: YES];
  [[[parent widthAnchor] constraintEqualToConstant: 200] setActive: YES];
  [[[parent heightAnchor] constraintEqualToConstant: 120] setActive: YES];
  [parent setBoundsSize: NSMakeSize(20000, 60)];
  NSView *child = AUTORELEASE([[NSView alloc] initWithFrame: NSMakeRect(8, 9, 20, 40)]);
  [child setAutoresizingMask: NSViewMaxXMargin | NSViewMaxYMargin];
  [parent addSubview: child];
  [window layoutIfNeeded];

  [parent setBoundsRotation: 90];
  [window layoutIfNeeded];
  NSRect projected = [parent convertRect: [child frame] toView: content];
  PASS(fabs(projected.size.width - 20) < 0.001 && fabs(projected.size.height - 40) < 0.001,
       "at 90 degrees the mixed-axis fallback keeps the solver dimensions");
  PASS(![parent needsLayout], "quarter-turn layout is complete");

  [parent setBoundsRotation: 180];
  NSSize x = contentVector(parent, content, NSMakeSize(1, 0));
  NSSize y = contentVector(parent, content, NSMakeSize(0, 1));
  PASS(x.width == -0.01 && x.height == 0 && y.width == 0 && y.height == -2,
       "the actual half-turn basis is diagonal at unequal scales");
  PASS([parent needsLayout], "switching to aligned mask dimensions invalidates the parent");
  [window layoutIfNeeded];
  NSSize size = [child frame].size;
  PASS(fabs(size.width - 20) < 0.001 && fabs(size.height - 40) < 0.001,
       "the next layout restores the fixed child dimensions in local units");
  projected = [parent convertRect: [child frame] toView: content];
  PASS(fabs(projected.size.width - 0.2) < 0.001 && fabs(projected.size.height - 80) < 0.001,
       "the fixed local dimensions project onto the scaled content axes");
  NSPoint before = NSMakePoint(NSMidX(projected), NSMidY(projected));
  PASS(hit(content, before) == child, "the content view hits the visible half-turned child");

  [window setContentSize: NSMakeSize(460, 350)];
  NSPoint after = NSMakePoint(before.x + 60, before.y + 50);
  PASS(hit(content, before) != child && hit(content, after) == child,
       "window resize moves the actual hit target by the anchored content delta");
  size = [child frame].size;
  PASS(fabs(size.width - 20) < 0.001 && fabs(size.height - 40) < 0.001,
       "resize retains the fixed dimensions under the half turn");

  [parent setBoundsRotation: 0];
  [parent setFrameRotation: 37.25];
  [window layoutIfNeeded];
  [parent setFrameRotation: 180];
  x = contentVector(parent, content, NSMakeSize(1, 0));
  y = contentVector(parent, content, NSMakeSize(0, 1));
  PASS(x.width == -0.01 && x.height == 0 && y.width == 0 && y.height == -2,
       "the absolute frame half turn is independent of the preceding angle");
  PASS([parent needsLayout], "the frame half turn invalidates the previous mixed-axis layout");
  [window layoutIfNeeded];
  size = [child frame].size;
  PASS(fabs(size.width - 20) < 0.001 && fabs(size.height - 40) < 0.001,
       "the frame half turn restores local dimensions without waiting for a resize");
  [parent setFrameRotation: 180];
  PASS(![parent needsLayout], "repeating the half turn leaves the completed layout valid");
  END_SET("fixed mask dimensions below rotated bounds")
  return 0;
}
