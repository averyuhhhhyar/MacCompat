// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_nswindow_fixture.h"
#include <logic_compat/gui/window.h>

extern MaccompatObject maccompat_fixture_nswindow_receiver(void);
extern int maccompat_fixture_nswindow_wait_for_close(void);
extern id objc_getClass(const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);

@interface NSWindow
- (void)orderFront:(id)sender;
- (signed char)isVisible;
- (void)close;
@end

__attribute__((objc_root_class))
@interface MaccompatNSWindowFixture
- (MaccompatObjcWord)runWindow;
@end

@implementation MaccompatNSWindowFixture
- (MaccompatObjcWord)runWindow
{
    NSWindow* window = (NSWindow*)maccompat_fixture_nswindow_receiver();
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
    return ![window isVisible];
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
