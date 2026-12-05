// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_window_fixture.h"
#include <logic_compat/objc/runtime.h>

extern MaccompatWindow* maccompat_fixture_window_open(const char*, int, int);
extern int maccompat_fixture_window_wait(MaccompatWindow*, int);
extern void maccompat_fixture_window_destroy(MaccompatWindow*);
extern id objc_getClass(const char*);
extern MaccompatObject class_createInstance(MaccompatClass, size_t);
extern MaccompatObject object_dispose(MaccompatObject);

__attribute__((objc_root_class))
@interface MaccompatFixtureWindowController
- (MaccompatObjcWord)runWindow;
@end

@implementation MaccompatFixtureWindowController
- (MaccompatObjcWord)runWindow
{
    MaccompatWindow* const window = maccompat_fixture_window_open(MACCOMPAT_FIXTURE_WINDOW_TITLE,
                                                                  MACCOMPAT_FIXTURE_WINDOW_WIDTH,
                                                                  MACCOMPAT_FIXTURE_WINDOW_HEIGHT);
    if (!window)
    {
        return 0;
    }
    const int event = maccompat_fixture_window_wait(window, 1000);
    const int next = maccompat_fixture_window_wait(window, 1);
    maccompat_fixture_window_destroy(window);
    return event == MACCOMPAT_WINDOW_CLOSE_REQUESTED && next == MACCOMPAT_WINDOW_TIMEOUT;
}
@end

int maccompat_fixture_window_run(void)
{
    const MaccompatClass cls = (MaccompatClass)objc_getClass("MaccompatFixtureWindowController");
    MaccompatFixtureWindowController* controller =
        (MaccompatFixtureWindowController*)class_createInstance(cls, 0);
    if (!controller)
    {
        return 0;
    }
    const MaccompatObjcWord result = [controller runWindow];
    object_dispose((MaccompatObject)controller);
    return result == 1;
}
