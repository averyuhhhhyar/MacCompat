// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/coregraphics_provider.h>

struct MaccompatCoreGraphicsBridge maccompat_host_coregraphics;

void CGContextSetRGBFillColor(CGContextRef context, double red, double green, double blue,
                              double alpha)
{
    maccompat_host_coregraphics.set_rgb_fill_color(context, red, green, blue, alpha);
}

void CGContextFillRect(CGContextRef context, CGRect rect)
{
    maccompat_host_coregraphics.fill_rect(context, rect);
}
