// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/gui/window.h>

struct MaccompatWindowBridge
{
    MaccompatWindow* (*open)(const char* title, int width, int height);
    int (*present)(MaccompatWindow*, const unsigned char*, size_t byte_count, size_t row_bytes);
    int (*wait)(MaccompatWindow* window, int timeout_ms);
    int (*wait_event)(MaccompatWindow* window, int timeout_ms, MaccompatWindowKey* key);
    void (*destroy)(MaccompatWindow* window);
};

#define MACCOMPAT_FIXTURE_WINDOW_TITLE "MacCompat Intel Mach-O fixture"
#define MACCOMPAT_FIXTURE_WINDOW_WIDTH 320
#define MACCOMPAT_FIXTURE_WINDOW_HEIGHT 200
#define MACCOMPAT_FIXTURE_FRAME_PADDING 8
#define MACCOMPAT_FIXTURE_RGB_TOP_LEFT 0xe02145U
#define MACCOMPAT_FIXTURE_RGB_AFTER_SPACE 0x28cce1U
#define MACCOMPAT_FIXTURE_RGB_TOP_RIGHT 0x158f32U
#define MACCOMPAT_FIXTURE_RGB_BOTTOM_LEFT 0x174ac2U
#define MACCOMPAT_FIXTURE_RGB_BOTTOM_RIGHT 0xe9b01cU
