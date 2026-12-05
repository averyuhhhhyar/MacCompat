// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>

struct MaccompatCoreGraphicsBridge
{
    void (*set_rgb_fill_color)(CGContextRef, double, double, double, double);
    void (*fill_rect)(CGContextRef, CGRect);
};

struct MaccompatGraphicsStateBridge
{
    void (*save)(CGContextRef);
    void (*restore)(CGContextRef);
};

#ifdef __cplusplus
namespace logic_compat
{
inline constexpr MaccompatGraphicsStateBridge graphics_state_provider{CGContextSaveGState,
                                                                      CGContextRestoreGState};
}
#endif
