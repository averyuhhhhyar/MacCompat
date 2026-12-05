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
    // Moves the user origin by an integral offset measured in the current,
    // possibly scaled, user axes.
    void CGContextTranslateCTM(CGContextRef context, double tx, double ty);
    // Multiplies the user axes by integral factors about the current origin.
    // Neither call moves an installed clip, which stays in device coordinates.
    // Fractional or non-finite arguments and non-finite results are ignored.
    void CGContextScaleCTM(CGContextRef context, double sx, double sy);
    // Saves the supported paint state, not backing pixels. Up to 64 saves
    // per draw; overflow aborts. Restoring an empty stack leaves the state alone.
    void CGContextSaveGState(CGContextRef context);
    void CGContextRestoreGState(CGContextRef context);

#ifdef __cplusplus
}
#endif
