// SPDX-License-Identifier: GPL-3.0-or-later
// CoreGraphics calls expressed as GNUstep graphics-context operators, so they
// draw through whichever backend the window uses.
#import "support.h"

#import <AppKit/AppKit.h>
#import <AppKit/DPSOperators.h>

static NSGraphicsContext* graphics(void* context)
{
    return (NSGraphicsContext*)context;
}

void logic_compat_CGContextSaveGState(void* context)
{
    if (context)
    {
        DPSgsave(graphics(context));
    }
}

void logic_compat_CGContextRestoreGState(void* context)
{
    if (context)
    {
        DPSgrestore(graphics(context));
    }
}

void logic_compat_CGContextTranslateCTM(void* context, double tx, double ty)
{
    if (context)
    {
        DPStranslate(graphics(context), tx, ty);
    }
}

void logic_compat_CGContextScaleCTM(void* context, double sx, double sy)
{
    if (context)
    {
        DPSscale(graphics(context), sx, sy);
    }
}

void logic_compat_CGContextClipToRect(void* context, LogicCompatCGRect rect)
{
    if (context)
    {
        DPSrectclip(graphics(context), rect.x, rect.y, rect.width, rect.height);
    }
}

void logic_compat_CGContextSetRGBFillColor(void* context, double red, double green, double blue,
                                           double alpha)
{
    if (context)
    {
        const CGFloat components[] = {red, green, blue, alpha};
        [graphics(context) GSSetFillColorspace:[NSColorSpace deviceRGBColorSpace]];
        [graphics(context) GSSetFillColor:components];
    }
}

void logic_compat_CGContextFillRect(void* context, LogicCompatCGRect rect)
{
    if (context)
    {
        DPSrectfill(graphics(context), rect.x, rect.y, rect.width, rect.height);
    }
}
