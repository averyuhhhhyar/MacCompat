// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Objective-C support for guests running on GNUstep's AppKit, built by clang
// into its own shared library. Declarations here are plain C.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    // Call once, before NSApplication exists. Registers defaults and keeps
    // AppKit inside this process: distributed notifications stay local and
    // NSWorkspace does not start other programs.
    void logic_compat_appkit_prepare(void);
    bool logic_compat_appkit_load_storyboard(const char* bundle, const char* name,
                                             void* application);

    extern const void* const logic_compat_application_icon_name;
    void logic_compat_appkit_set_icon_bundle(const char* canonical_path);

    // X11 physical key code to Mac virtual key code; UINT16_MAX if unmapped.
    uint16_t logic_compat_macos_key_code(unsigned code);

    uint8_t logic_compat_LMGetKbdType(void);
    const void* logic_compat_TISCopyCurrentKeyboardLayoutInputSource(void);
    const void* logic_compat_TISGetInputSourceProperty(const void* source, const void* key);
    extern const void* const logic_compat_tis_unicode_layout_data;
    extern const void* const logic_compat_tis_keyboard_source_changed;

    typedef void (*LogicCompatNotificationCallback)(const void* center, void* observer,
                                                    const void* name, const void* object,
                                                    const void* user_info);
    const void* logic_compat_cf_distributed_center(void);
    void logic_compat_cf_add_observer(const void* center, const void* observer,
                                      LogicCompatNotificationCallback callback, const void* name,
                                      const void* object, int64_t behavior);
    void logic_compat_cf_remove_observer(const void* center, const void* observer, const void* name,
                                         const void* object);

    int32_t logic_compat_UCKeyTranslate(const void* layout, uint16_t key, uint16_t action,
                                        uint32_t modifiers, uint32_t keyboard_type,
                                        uint32_t options, uint32_t* dead_key_state,
                                        unsigned long capacity, unsigned long* length,
                                        uint16_t* output);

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

    typedef struct LogicCompatCGAffineTransform
    {
        double a, b, c, d, tx, ty;
    } LogicCompatCGAffineTransform;

    // Paths use NSBezierPath storage, shared with the AppKit drawing glue.
    void* logic_compat_CGPathCreateMutable(void);
    void logic_compat_CGPathRelease(const void* path);
    void logic_compat_CGPathMoveToPoint(void* path, const LogicCompatCGAffineTransform* transform,
                                        double x, double y);
    void logic_compat_CGPathAddLineToPoint(void* path,
                                           const LogicCompatCGAffineTransform* transform, double x,
                                           double y);
    void logic_compat_CGPathAddCurveToPoint(void* path,
                                            const LogicCompatCGAffineTransform* transform,
                                            double x1, double y1, double x2, double y2, double x,
                                            double y);
    void logic_compat_CGPathCloseSubpath(void* path);

    extern const void* const logic_compat_imageio_pixel_width;
    extern const void* const logic_compat_imageio_pixel_height;
    const void* logic_compat_CGImageSourceCreateWithURL(const void* url, const void* options);
    size_t logic_compat_CGImageSourceGetCount(const void* source);
    const void* logic_compat_CGImageSourceCopyPropertiesAtIndex(const void* source, size_t index,
                                                                const void* options);
    const void* logic_compat_CGImageDestinationCreateWithURL(const void* url, const void* type,
                                                             size_t count, const void* options);
    void logic_compat_CGImageDestinationAddImageFromSource(const void* destination,
                                                           const void* source, size_t index,
                                                           const void* properties);
    bool logic_compat_CGImageDestinationFinalize(const void* destination);

    // A parsed NIBArchive file. The types are numbered as in the file.
    enum
    {
        LogicCompatNibInt8,
        LogicCompatNibInt16,
        LogicCompatNibInt32,
        LogicCompatNibInt64,
        LogicCompatNibFalse,
        LogicCompatNibTrue,
        LogicCompatNibFloat,
        LogicCompatNibDouble,
        LogicCompatNibData,
        LogicCompatNibNull,
        LogicCompatNibObjectReference
    };

    typedef struct LogicCompatNibText
    {
        const char* bytes;
        size_t length;
    } LogicCompatNibText;

    typedef struct LogicCompatNibValue
    {
        LogicCompatNibText key;
        unsigned char type;
        // The integer, the boolean as 0 or 1, or the referenced object's
        // index, which is always below object_count.
        long long integer;
        double real;
        const void* data;
        size_t data_length;
    } LogicCompatNibValue;

    typedef struct LogicCompatNibObject
    {
        LogicCompatNibText class_name;
        const LogicCompatNibText* fallback_class_names;
        size_t fallback_count;
        const LogicCompatNibValue* values;
        size_t value_count;
    } LogicCompatNibObject;

    typedef struct LogicCompatNibArchive
    {
        void* storage;
        const LogicCompatNibObject* objects;
        size_t object_count;
    } LogicCompatNibArchive;

    // Copies and parses a file. On failure writes a message to error.
    typedef bool (*LogicCompatNibParse)(const void* bytes, size_t size,
                                        LogicCompatNibArchive* archive, char* error,
                                        size_t error_size);
    typedef void (*LogicCompatNibRelease)(LogicCompatNibArchive* archive);

    // Supplies the NIBArchive parser. With it every AppKit nib-loading path
    // also reads NIBArchive files.
    void logic_compat_appkit_set_nib_parser(LogicCompatNibParse parse,
                                            LogicCompatNibRelease release);

    // Loads a nib file for an owner (an Objective-C object). Its top-level
    // objects live until the process exits. Failures are logged.
    bool logic_compat_appkit_load_nib(const char* path, void* owner);

#ifdef __cplusplus
}
#endif
