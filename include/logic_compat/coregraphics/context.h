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
    // Intersects the current clip with an integral rectangle. Negative extents
    // are standardized; a non-finite or fractional component gives an empty clip.
    void CGContextClipToRect(CGContextRef context, CGRect rect);
    // Adds an integral user-to-device offset to future rectangles; an existing
    // clip stays in device coordinates. Invalid offsets or non-finite sums are ignored.
    void CGContextTranslateCTM(CGContextRef context, double tx, double ty);
    // Saves the supported paint state, not backing pixels. Up to 64 saves
    // per draw; overflow aborts. Restoring an empty stack leaves the state alone.
    void CGContextSaveGState(CGContextRef context);
    void CGContextRestoreGState(CGContextRef context);

#ifdef __cplusplus
}
#endif
