// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>
#include <logic_compat/objc/runtime.h>

#define MACCOMPAT_GUEST_NSWINDOW_WIDTH 276
#define MACCOMPAT_GUEST_NSWINDOW_HEIGHT 184

struct MaccompatNSWindowBridge
{
    MaccompatObject receiver;
    void* context;
    int (*wait_for_close)(void* context);
    int (*post_close)(void);
    int (*verify_frame)(int after_space);
    void (*set_rgb_fill_color)(CGContextRef, double, double, double, double);
    void (*fill_rect)(CGContextRef, CGRect);
};
