// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>

struct MaccompatCoreGraphicsBridge
{
    void (*set_rgb_fill_color)(CGContextRef, double, double, double, double);
    void (*fill_rect)(CGContextRef, CGRect);
};
