// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

#define MACCOMPAT_GUEST_NSWINDOW_WIDTH 276
#define MACCOMPAT_GUEST_NSWINDOW_HEIGHT 184

struct MaccompatNSWindowBridge
{
    MaccompatObject receiver;
    void* context;
    int (*wait_for_close)(void* context);
    int (*post_close)(void);
    int (*present)(void* context, const unsigned char* pixels, size_t byte_count, size_t row_bytes,
                   int after_space);
};
