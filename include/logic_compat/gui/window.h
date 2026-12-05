// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct MaccompatWindow MaccompatWindow;

    enum
    {
        MACCOMPAT_WINDOW_ERROR = -1,
        MACCOMPAT_WINDOW_TIMEOUT = 0,
        MACCOMPAT_WINDOW_CLOSE_REQUESTED = 1
    };

    // Single-window interface. Use only on the process main thread.
    MaccompatWindow* logic_compat_window_open(const char* title, int width, int height);

    // Waits 1–1000 milliseconds for a close request. A request does not close
    // the window; the caller must destroy it explicitly.
    int logic_compat_window_wait(MaccompatWindow* window, int timeout_ms);
    void logic_compat_window_destroy(MaccompatWindow* window);

#ifdef __cplusplus
}
#endif
