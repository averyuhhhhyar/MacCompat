/* SPDX-License-Identifier: GPL-3.0-or-later */
#import <Foundation/NSAffineTransform.h>
#import <objc/runtime.h>
#ifdef TEST_BUFFERED_CATEGORY
#include <dlfcn.h>
#endif
#include <math.h>
#include <stdio.h>

static CGFloat observed;

@implementation NSAffineTransform (EarlyRadiansReplacement)
- (void) rotateByRadians: (CGFloat)angle
{
  observed = angle;
}
@end

int main(int argc, char **argv)
{
#ifdef TEST_BUFFERED_CATEGORY
  // Link with libobjc alone so the category is buffered until Base is opened.
  if (argc != 2 || objc_lookUpClass("NSAffineTransform") != Nil)
    return 1;
  if (dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL) == NULL)
    {
      fprintf(stderr, "%s\n", dlerror());
      return 2;
    }
  Class cls = objc_lookUpClass("NSAffineTransform");
#else
  Class cls = [NSAffineTransform class];
#endif
  NSAffineTransform *t = [[cls alloc] init];
  [t rotateByDegrees: 89];
  BOOL ordinary = observed == acos(-1.0) * 89 / 180;
  [t rotateByDegrees: 90];
  BOOL exact = observed == acos(-1.0) / 2;
  [t release];
  return ordinary && exact ? 0 : 3;
}
