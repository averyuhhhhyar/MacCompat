/* SPDX-License-Identifier: GPL-3.0-or-later */
#import "Testing.h"
#import <Foundation/NSAffineTransform.h>
#import <objc/runtime.h>
#include <math.h>

static BOOL sameMatrix(NSAffineTransformStruct a, NSAffineTransformStruct b)
{
  return a.m11 == b.m11 && a.m12 == b.m12 && a.m21 == b.m21 && a.m22 == b.m22 &&
         a.tX == b.tX && a.tY == b.tY;
}

static void checkTurn(CGFloat angle, CGFloat cosine, CGFloat sine)
{
  NSAffineTransform *t = [NSAffineTransform transform];
  [t translateXBy: 17 yBy: -23];
  [t scaleXBy: 0.01 yBy: 2];
  [t rotateByDegrees: angle];
  NSAffineTransformStruct expected = {0.01 * cosine, 2 * sine, -0.01 * sine, 2 * cosine, 17, -23};
  PASS(sameMatrix([t transformStruct], expected), "exact degree rotation %g", (double)angle);
}

@interface QuadrantRadiansRecorder : NSAffineTransform
{
@public
  CGFloat received;
}
@end
@implementation QuadrantRadiansRecorder
- (void) rotateByRadians: (CGFloat)angle
{
  received = angle;
}
@end

static CGFloat interceptedRadians;

static void recordRadians(id self, SEL selector, CGFloat angle)
{
  (void)self;
  (void)selector;
  interceptedRadians = angle;
}

int main(void)
{
  START_SET("exact quadrant construction")
  checkTurn(0, 1, 0);
  checkTurn(90, 0, 1);
  checkTurn(-90, 0, -1);
  checkTurn(180, -1, 0);
  checkTurn(-180, -1, 0);
  checkTurn(270, 0, -1);
  checkTurn(-270, 0, 1);
  checkTurn(720, 1, 0);
  checkTurn(-1080, 1, 0);
  checkTurn(810, 0, 1);
  checkTurn(-990, 0, 1);
  checkTurn(ldexp(90.0, 60), 1, 0);

  NSAffineTransform *t = [NSAffineTransform transform];
  [t rotateByDegrees: -90];
  [t translateXBy: 4 yBy: 5];
  [t rotateByDegrees: 450];
  NSAffineTransformStruct composed = {1, 0, 0, 1, 5, -4};
  PASS(sameMatrix([t transformStruct], composed), "interleaved rotation and translation compose");
  NSPoint p = [t transformPoint: NSMakePoint(3, 7)];
  PASS(p.x == 8 && p.y == 3, "composed transform applies its translation");

  const CGFloat pi = acos(-1.0);
  CGFloat above = sizeof(CGFloat) == sizeof(double) ? nextafter(90, 180) : nextafterf(90, 180);
  CGFloat below = sizeof(CGFloat) == sizeof(double) ? nextafter(90, 0) : nextafterf(90, 0);
  CGFloat angles[] = {below, above, -below, -above, 3e-8, -1e-15, 37.25, 721.5};
  for (unsigned int i = 0; i < sizeof(angles) / sizeof(angles[0]); i++)
    {
      NSAffineTransform *degrees = [NSAffineTransform transform];
      NSAffineTransform *radians = [NSAffineTransform transform];
      CGFloat input = pi * angles[i] / 180;
      [degrees rotateByDegrees: angles[i]];
      [radians rotateByRadians: input];
      PASS(sameMatrix([degrees transformStruct], [radians transformStruct]),
           "non-quadrant degree input %.17g retains its radians result", (double)angles[i]);
    }
  NSAffineTransform *radians = [NSAffineTransform transform];
  [radians rotateByRadians: pi];
  PASS([radians transformStruct].m12 == sin((double)pi), "radians are not snapped at pi");

  QuadrantRadiansRecorder *recorder = AUTORELEASE([NSClassFromString(@"QuadrantRadiansRecorder") new]);
  [recorder rotateByDegrees: 180];
  PASS(recorder != nil && recorder->received == pi,
       "inherited degree rotation still calls the radians override");
  Method method = class_getInstanceMethod([NSAffineTransform class], @selector(rotateByRadians:));
  IMP previous = method_setImplementation(method, (IMP)recordRadians);
  @try
    {
      [t rotateByDegrees: 89];
      PASS(interceptedRadians == pi * 89 / 180, "a replacement receives a non-quadrant rotation");
      [t rotateByDegrees: 90];
      PASS(interceptedRadians == pi / 2, "a replacement also receives an exact quarter turn");
    }
  @finally
    {
      method_setImplementation(method, previous);
    }
  checkTurn(90, 0, 1);
  END_SET("exact quadrant construction")
  return 0;
}
