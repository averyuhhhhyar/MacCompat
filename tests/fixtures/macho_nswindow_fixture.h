// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/objc/runtime.h>

struct MaccompatNSWindowBridge
{
    MaccompatObject receiver;
    void* context;
    int (*wait_for_close)(void* context);
};
