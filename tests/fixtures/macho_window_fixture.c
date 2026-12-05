// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_window_fixture.h"

extern MaccompatWindow* maccompat_fixture_window_open(const char*, int, int);
extern int maccompat_fixture_window_wait(MaccompatWindow*, int);
extern void maccompat_fixture_window_destroy(MaccompatWindow*);

int maccompat_fixture_window_run(void)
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
