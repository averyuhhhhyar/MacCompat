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

    // The current draw context supports normal source-over on opaque RGBA8,
    // with components in [0, 1] and integral rectangles in lower-left coordinates.
    void CGContextSetRGBFillColor(CGContextRef context, double red, double green, double blue,
                                  double alpha);
    void CGContextFillRect(CGContextRef context, CGRect rect);

#ifdef __cplusplus
}
#endif
