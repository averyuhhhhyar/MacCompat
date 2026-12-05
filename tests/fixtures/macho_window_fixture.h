// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/gui/window.h>

struct MaccompatWindowBridge
{
    MaccompatWindow* (*open)(const char* title, int width, int height);
    int (*wait)(MaccompatWindow* window, int timeout_ms);
    void (*destroy)(MaccompatWindow* window);
};

#define MACCOMPAT_FIXTURE_WINDOW_TITLE "MacCompat Intel Mach-O fixture"
#define MACCOMPAT_FIXTURE_WINDOW_WIDTH 320
#define MACCOMPAT_FIXTURE_WINDOW_HEIGHT 200
