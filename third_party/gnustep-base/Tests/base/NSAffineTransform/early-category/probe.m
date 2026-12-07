/* SPDX-License-Identifier: GPL-3.0-or-later */
#import <Foundation/NSAffineTransform.h>
#import <objc/runtime.h>
#ifdef TEST_BUFFERED_CATEGORY
#include <dlfcn.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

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
  const char *library = argc == 2 ? argv[1] : getenv("GSTEST_AFFINE_BASE");
  if (argc > 2 || library == NULL || *library == '\0' || objc_lookUpClass("NSAffineTransform") != Nil)
    {
      fprintf(stderr, "Expected an explicit Base library path and a runtime without Foundation\n");
      return 1;
    }
  if (dlopen(library, RTLD_NOW | RTLD_GLOBAL) == NULL)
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
  if (!ordinary || !exact)
    {
      fprintf(stderr, "Failed test: category radians replacement: ordinary=%d exact=%d\n",
              ordinary, exact);
      return 3;
    }
  fprintf(stderr, "Passed test: category radians replacement received both degree rotations\n");
  return 0;
}
