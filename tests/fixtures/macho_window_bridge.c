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

int maccompat_fixture_window_wait_event(MaccompatWindow* window, int timeout_ms,
                                        MaccompatWindowKey* key)
{
    return maccompat_fixture_host_window.wait_event(window, timeout_ms, key);
}

int maccompat_fixture_window_present(MaccompatWindow* window, const unsigned char* pixels,
                                     size_t byte_count, size_t row_bytes)
{
    return maccompat_fixture_host_window.present(window, pixels, byte_count, row_bytes);
}

void maccompat_fixture_window_destroy(MaccompatWindow* window)
{
    maccompat_fixture_host_window.destroy(window);
}
