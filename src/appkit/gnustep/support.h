// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Objective-C support for guests running on GNUstep's AppKit, built by clang
// into its own shared library. Declarations here are plain C.
#ifdef __cplusplus
extern "C"
{
#endif

    // Call once, before NSApplication exists. Registers defaults and keeps
    // AppKit inside this process: distributed notifications stay local and
    // NSWorkspace does not start other programs.
    void logic_compat_appkit_prepare(void);

    typedef struct LogicCompatCGRect
    {
        double x, y, width, height;
    } LogicCompatCGRect;

    // CoreGraphics entry points for guests. A CGContextRef is the
    // NSGraphicsContext that -[NSGraphicsContext CGContext] returns. A null
    // context is ignored.
    void logic_compat_CGContextSaveGState(void* context);
    void logic_compat_CGContextRestoreGState(void* context);
    void logic_compat_CGContextTranslateCTM(void* context, double tx, double ty);
    void logic_compat_CGContextScaleCTM(void* context, double sx, double sy);
    void logic_compat_CGContextClipToRect(void* context, LogicCompatCGRect rect);
    void logic_compat_CGContextSetRGBFillColor(void* context, double red, double green, double blue,
                                               double alpha);
    void logic_compat_CGContextFillRect(void* context, LogicCompatCGRect rect);

#ifdef __cplusplus
}
#endif
