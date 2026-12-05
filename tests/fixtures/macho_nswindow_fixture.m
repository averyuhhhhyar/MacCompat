// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_nswindow_fixture.h"
#include <logic_compat/gui/window.h>

extern MaccompatObject maccompat_fixture_nswindow_receiver(void);
extern int maccompat_fixture_nswindow_wait_for_close(void);
extern id objc_getClass(const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);

typedef struct CGPoint
{
    double x, y;
} CGPoint;
typedef struct CGSize
{
    double width, height;
} CGSize;
typedef struct CGRect
{
    CGPoint origin;
    CGSize size;
} CGRect;

@interface NSWindow
+ (instancetype)alloc;
- (instancetype)initWithContentRect:(CGRect)rect
                          styleMask:(unsigned long)style
                            backing:(unsigned long)backing
                              defer:(signed char)defer;
- (void)orderFront:(id)sender;
- (signed char)isVisible;
- (void)close;
- (void)release;
@end

__attribute__((objc_root_class))
@interface MaccompatNSWindowFixture
- (MaccompatObjcWord)runWindow;
@end

@implementation MaccompatNSWindowFixture
- (MaccompatObjcWord)runWindow
{
#ifdef MACCOMPAT_FIXTURE_GUEST_NSWINDOW
    const Class window_class = (Class)objc_getClass("NSWindow");
    const CGRect rect = {{0, 0}, {MACCOMPAT_GUEST_NSWINDOW_WIDTH, MACCOMPAT_GUEST_NSWINDOW_HEIGHT}};
    NSWindow* allocated = [window_class alloc];
    if (!allocated)
    {
        return 0;
    }
    NSWindow* invalid = [allocated initWithContentRect:rect styleMask:3 backing:0 defer:1];
    if (invalid)
    {
        [invalid release];
        return 0;
    }
    CGRect fractional = rect;
    fractional.size.width += 0.5;
    invalid = [[window_class alloc] initWithContentRect:fractional styleMask:3 backing:2 defer:1];
    if (invalid)
    {
        [invalid release];
        return 0;
    }
    NSWindow* window = [[window_class alloc] initWithContentRect:rect
                                                       styleMask:3
                                                         backing:2
                                                           defer:1];
#else
    NSWindow* window = (NSWindow*)maccompat_fixture_nswindow_receiver();
#endif
    if (!window || !objc_getClass("NSWindow") || [window isVisible])
    {
        return 0;
    }
    [window orderFront:(id)0];
    [window orderFront:(id)0];
    if (![window isVisible] ||
        maccompat_fixture_nswindow_wait_for_close() != MACCOMPAT_WINDOW_CLOSE_REQUESTED ||
        ![window isVisible])
    {
        return 0;
    }
    [window close];
    [window close];
    const int closed = ![window isVisible];
#ifdef MACCOMPAT_FIXTURE_GUEST_NSWINDOW
    [window release];
    NSWindow* replacement = [window_class alloc];
    const int freed = replacement != (id)0;
    [replacement release];
    return closed && freed;
#else
    return closed;
#endif
}
@end

int maccompat_fixture_window_run(void)
{
    const MaccompatClass cls = (MaccompatClass)objc_getClass("MaccompatNSWindowFixture");
    MaccompatNSWindowFixture* fixture = (MaccompatNSWindowFixture*)class_createInstance(cls, 0);
    if (!fixture)
    {
        return 0;
    }
    const MaccompatObjcWord result = [fixture runWindow];
    object_dispose((MaccompatObject)fixture);
    return result == 1;
}
