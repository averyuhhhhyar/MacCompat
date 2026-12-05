// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_window_fixture.h"

struct MaccompatWindowBridge maccompat_fixture_host_window;

MaccompatWindow* maccompat_fixture_window_open(const char* title, int width, int height)
{
    return maccompat_fixture_host_window.open(title, width, height);
}

int maccompat_fixture_window_wait(MaccompatWindow* window, int timeout_ms)
{
    return maccompat_fixture_host_window.wait(window, timeout_ms);
}

void maccompat_fixture_window_destroy(MaccompatWindow* window)
{
    maccompat_fixture_host_window.destroy(window);
}
