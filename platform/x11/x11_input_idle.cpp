// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/platform/x11_input_idle.hpp>

#ifdef LOGIC_HAVE_XSS
#include <memory>

#include <X11/Xlib.h>
#include <X11/extensions/scrnsaver.h>
#endif

namespace logic_compat::platform
{
namespace
{
#ifdef LOGIC_HAVE_XSS
bool xlib_ready() noexcept
{
    static const bool initialized = XInitThreads() != 0;
    return initialized;
}
#endif
} // namespace

void prepare_x11_input_idle() noexcept
{
#ifdef LOGIC_HAVE_XSS
    xlib_ready();
#endif
}

double x11_input_idle_seconds() noexcept
{
#ifdef LOGIC_HAVE_XSS
    if (!xlib_ready())
    {
        return 0;
    }
    const std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr),
                                                                     &XCloseDisplay);
    if (!display)
    {
        return 0;
    }
    XScreenSaverInfo info{};
    int event_base;
    int error_base;
    const bool found =
        XScreenSaverQueryExtension(display.get(), &event_base, &error_base) &&
        XScreenSaverQueryInfo(display.get(), DefaultRootWindow(display.get()), &info);
    return found ? static_cast<double>(info.idle) / 1000.0 : 0;
#else
    return 0;
#endif
}

} // namespace logic_compat::platform
