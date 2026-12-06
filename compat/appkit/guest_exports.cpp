// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/guest_exports.hpp>

#include "gnustep/gnustep_support.h"

#include <logic_compat/appkit/gnustep_appkit.hpp>

#include <array>

namespace logic_compat::appkit
{

GuestExports guest_exports() noexcept
{
    using macho::host_function;
    using macho::HostSymbol;
    static const std::array appkit{
        host_function("_NSApplicationMain", &application_main),
        HostSymbol{"_NSImageNameApplicationIcon",
                   reinterpret_cast<uptr>(&logic_compat_application_icon_name),
                   sizeof(logic_compat_application_icon_name)},
    };
    static const std::array core_graphics{
        host_function("_CGEventSourceSecondsSinceLastEventType", &seconds_since_last_input),
        host_function("_CGContextSaveGState", &logic_compat_CGContextSaveGState),
        host_function("_CGContextRestoreGState", &logic_compat_CGContextRestoreGState),
        host_function("_CGContextTranslateCTM", &logic_compat_CGContextTranslateCTM),
        host_function("_CGContextScaleCTM", &logic_compat_CGContextScaleCTM),
        host_function("_CGContextClipToRect", &logic_compat_CGContextClipToRect),
        host_function("_CGContextSetRGBFillColor", &logic_compat_CGContextSetRGBFillColor),
        host_function("_CGContextFillRect", &logic_compat_CGContextFillRect),
        host_function("_CGPathCreateMutable", &logic_compat_CGPathCreateMutable),
        host_function("_CGPathRelease", &logic_compat_CGPathRelease),
        host_function("_CGPathMoveToPoint", &logic_compat_CGPathMoveToPoint),
        host_function("_CGPathAddLineToPoint", &logic_compat_CGPathAddLineToPoint),
        host_function("_CGPathAddCurveToPoint", &logic_compat_CGPathAddCurveToPoint),
        host_function("_CGPathCloseSubpath", &logic_compat_CGPathCloseSubpath),
    };
    static const std::array carbon{
        host_function("_LMGetKbdType", &logic_compat_LMGetKbdType),
        host_function("_TISCopyCurrentKeyboardLayoutInputSource",
                      &logic_compat_TISCopyCurrentKeyboardLayoutInputSource),
        host_function("_TISGetInputSourceProperty", &logic_compat_TISGetInputSourceProperty),
        HostSymbol{"_kTISPropertyUnicodeKeyLayoutData",
                   reinterpret_cast<uptr>(&logic_compat_tis_unicode_layout_data), sizeof(void*)},
        HostSymbol{"_kTISNotifySelectedKeyboardInputSourceChanged",
                   reinterpret_cast<uptr>(&logic_compat_tis_keyboard_source_changed),
                   sizeof(void*)},
    };
    static const std::array image_io{
        host_function("_CGImageSourceCreateWithURL", &logic_compat_CGImageSourceCreateWithURL),
        host_function("_CGImageSourceGetCount", &logic_compat_CGImageSourceGetCount),
        host_function("_CGImageSourceCopyPropertiesAtIndex",
                      &logic_compat_CGImageSourceCopyPropertiesAtIndex),
        host_function("_CGImageDestinationCreateWithURL",
                      &logic_compat_CGImageDestinationCreateWithURL),
        host_function("_CGImageDestinationAddImageFromSource",
                      &logic_compat_CGImageDestinationAddImageFromSource),
        host_function("_CGImageDestinationFinalize", &logic_compat_CGImageDestinationFinalize),
        HostSymbol{"_kCGImagePropertyPixelWidth",
                   reinterpret_cast<uptr>(&logic_compat_imageio_pixel_width), sizeof(void*)},
        HostSymbol{"_kCGImagePropertyPixelHeight",
                   reinterpret_cast<uptr>(&logic_compat_imageio_pixel_height), sizeof(void*)},
    };
    static const std::array core_foundation{
        host_function("_CFNotificationCenterGetDistributedCenter",
                      &logic_compat_cf_distributed_center),
        host_function("_CFNotificationCenterAddObserver", &logic_compat_cf_add_observer),
        host_function("_CFNotificationCenterRemoveObserver", &logic_compat_cf_remove_observer),
    };
    static const std::array core_services{
        host_function("_UCKeyTranslate", &logic_compat_UCKeyTranslate)};
    return {appkit, core_graphics, carbon, image_io, core_foundation, core_services};
}

} // namespace logic_compat::appkit
