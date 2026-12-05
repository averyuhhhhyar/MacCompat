// SPDX-License-Identifier: GPL-3.0-or-later
// CoreGraphics calls expressed as GNUstep graphics-context operators, so they
// draw through whichever backend the window uses.
#import <logic_compat/appkit/gnustep_support.h>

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

static NSPoint path_point(const LogicCompatCGAffineTransform* transform, double x, double y)
{
    if (transform)
    {
        return NSMakePoint(transform->a * x + transform->c * y + transform->tx,
                           transform->b * x + transform->d * y + transform->ty);
    }
    return NSMakePoint(x, y);
}

void* logic_compat_CGPathCreateMutable(void)
{
    return [[NSBezierPath alloc] init];
}

void logic_compat_CGPathRelease(const void* path)
{
    [(NSBezierPath*)path release];
}

void logic_compat_CGPathMoveToPoint(void* path, const LogicCompatCGAffineTransform* transform,
                                    double x, double y)
{
    [(NSBezierPath*)path moveToPoint:path_point(transform, x, y)];
}

void logic_compat_CGPathAddLineToPoint(void* path, const LogicCompatCGAffineTransform* transform,
                                       double x, double y)
{
    [(NSBezierPath*)path lineToPoint:path_point(transform, x, y)];
}

void logic_compat_CGPathAddCurveToPoint(void* path, const LogicCompatCGAffineTransform* transform,
                                        double x1, double y1, double x2, double y2, double x,
                                        double y)
{
    [(NSBezierPath*)path curveToPoint:path_point(transform, x, y)
                        controlPoint1:path_point(transform, x1, y1)
                        controlPoint2:path_point(transform, x2, y2)];
}

void logic_compat_CGPathCloseSubpath(void* path)
{
    [(NSBezierPath*)path closePath];
}

@implementation NSColor (LogicCompatCGColor)
- (const void*)CGColor
{
    return self;
}
@end
