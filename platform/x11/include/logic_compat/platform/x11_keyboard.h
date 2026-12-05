// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C"
{
#endif

    enum
    {
        LOGIC_X11_KEYCODE_COUNT = 256,
        LOGIC_X11_KEYBOARD_LEVEL_COUNT = 4
    };

    // The four columns are base, Shift, Caps Lock, and Shift + Caps Lock.
    // Entries without a symbol are zero.
    bool logic_x11_read_keyboard(
        unsigned long symbols[LOGIC_X11_KEYCODE_COUNT][LOGIC_X11_KEYBOARD_LEVEL_COUNT]);

    // Watchers are owned and used by a single event-loop thread.
    void* logic_x11_open_keyboard_watch(void);
    void logic_x11_close_keyboard_watch(void* watch);
    int logic_x11_keyboard_watch_fd(const void* watch);
    bool logic_x11_keyboard_watch_has_buffered_events(const void* watch);
    bool logic_x11_keyboard_watch_drain_changes(void* watch);

#ifdef __cplusplus
}
#endif
