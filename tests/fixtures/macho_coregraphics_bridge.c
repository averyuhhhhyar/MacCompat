// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/coregraphics_provider.h>

struct MaccompatCoreGraphicsBridge maccompat_host_coregraphics;
struct MaccompatGraphicsStateBridge maccompat_host_graphics_state;
void (*maccompat_host_clip_to_rect)(CGContextRef, CGRect);
void (*maccompat_host_translate_ctm)(CGContextRef, double, double);
void (*maccompat_host_scale_ctm)(CGContextRef, double, double);

void CGContextScaleCTM(CGContextRef context, double sx, double sy)
{
    maccompat_host_scale_ctm(context, sx, sy);
}

void CGContextTranslateCTM(CGContextRef context, double tx, double ty)
{
    maccompat_host_translate_ctm(context, tx, ty);
}

void CGContextClipToRect(CGContextRef context, CGRect rect)
{
    maccompat_host_clip_to_rect(context, rect);
}

void CGContextSaveGState(CGContextRef context)
{
    maccompat_host_graphics_state.save(context);
}

void CGContextRestoreGState(CGContextRef context)
{
    maccompat_host_graphics_state.restore(context);
}

void CGContextSetRGBFillColor(CGContextRef context, double red, double green, double blue,
                              double alpha)
{
    maccompat_host_coregraphics.set_rgb_fill_color(context, red, green, blue, alpha);
}

void CGContextFillRect(CGContextRef context, CGRect rect)
{
    maccompat_host_coregraphics.fill_rect(context, rect);
}
