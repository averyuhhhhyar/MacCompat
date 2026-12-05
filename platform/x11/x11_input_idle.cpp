// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/platform/x11_input_idle.hpp>

#ifdef LOGIC_HAVE_XSS
#include <X11/Xlib.h>
#include <X11/extensions/scrnsaver.h>
#endif

namespace logic_compat::appkit
{
namespace
{
constexpr std::int32_t hid_system_state = 1;
constexpr std::uint32_t any_input_event = 0xFFFFFFFFU;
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

double seconds_since_last_input(std::int32_t state, std::uint32_t event) noexcept
{
    if (state != hid_system_state || event != any_input_event)
    {
        return 0;
    }
#ifdef LOGIC_HAVE_XSS
    if (!xlib_ready())
    {
        return 0;
    }
    Display* const display = XOpenDisplay(nullptr);
    if (!display)
    {
        return 0;
    }
    XScreenSaverInfo info{};
    int event_base;
    int error_base;
    const bool found = XScreenSaverQueryExtension(display, &event_base, &error_base) &&
                       XScreenSaverQueryInfo(display, DefaultRootWindow(display), &info);
    XCloseDisplay(display);
    return found ? static_cast<double>(info.idle) / 1000.0 : 0;
#else
    return 0;
#endif
}

} // namespace logic_compat::appkit
