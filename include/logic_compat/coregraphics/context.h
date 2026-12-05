// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct CGPoint
    {
        double x, y;
    } CGPoint;

    typedef struct CGSize
    {
        double width, height;
    } CGSize;

    typedef struct CGRect
    {
        CGPoint origin;
        CGSize size;
    } CGRect;

    typedef struct CGContext* CGContextRef;

    // Only the current draw callback's context, opaque RGB, and integral
    // rectangles are supported. Coordinates use a lower-left origin.
    void CGContextSetRGBFillColor(CGContextRef context, double red, double green, double blue,
                                  double alpha);
    void CGContextFillRect(CGContextRef context, CGRect rect);

#ifdef __cplusplus
}
#endif
