// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct MaccompatWindow MaccompatWindow;

    enum
    {
        MACCOMPAT_WINDOW_ERROR = -1,
        MACCOMPAT_WINDOW_TIMEOUT = 0,
        MACCOMPAT_WINDOW_CLOSE_REQUESTED = 1,
        MACCOMPAT_WINDOW_KEY_DOWN = 2
    };

    typedef enum
    {
        MACCOMPAT_WINDOW_KEY_SPACE = 1
    } MaccompatWindowKey;

    // Single-window interface. Use only on the process main thread.
    MaccompatWindow* logic_compat_window_open(const char* title, int width, int height);

    // Copies top-down, opaque RGBA8 pixels matching the window's pixel size.
    // The buffer address and stride must be 4-byte aligned, with every row
    // fully backed including padding. Returns 1 on success, 0 on failure.
    int logic_compat_window_present_rgba(MaccompatWindow* window, const unsigned char* pixels,
                                         size_t byte_count, size_t row_bytes);

    // Waits 1–1000 milliseconds for a close request. A request does not close
    // the window; the caller must destroy it explicitly.
    int logic_compat_window_wait(MaccompatWindow* window, int timeout_ms);
    // Also reports a non-repeating Space key-down for this window. The key
    // output is required and is updated only on MACCOMPAT_WINDOW_KEY_DOWN.
    int logic_compat_window_wait_event(MaccompatWindow* window, int timeout_ms,
                                       MaccompatWindowKey* key);
    void logic_compat_window_destroy(MaccompatWindow* window);

#ifdef __cplusplus
}
#endif
