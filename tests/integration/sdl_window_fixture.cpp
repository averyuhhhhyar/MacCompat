// SPDX-License-Identifier: GPL-3.0-or-later
#include "sdl_window_fixture.hpp"

#include "../fixtures/macho_window_fixture.h"

#include <array>
#include <iostream>
#include <string_view>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_video.h>

#ifdef LOGIC_TEST_X11_CLOSE
#include <bit>
#include <memory>

#include <SDL3/SDL_properties.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif

namespace
{

SDL_WindowID fixture_id = 0;
unsigned frames_presented = 0;
bool destroyed = false;

constexpr int frame_width = MACCOMPAT_FIXTURE_WINDOW_WIDTH;
constexpr int frame_height = MACCOMPAT_FIXTURE_WINDOW_HEIGHT;
constexpr std::array quadrant_colors{
    MACCOMPAT_FIXTURE_RGB_TOP_LEFT, MACCOMPAT_FIXTURE_RGB_TOP_RIGHT,
    MACCOMPAT_FIXTURE_RGB_BOTTOM_LEFT, MACCOMPAT_FIXTURE_RGB_BOTTOM_RIGHT};

unsigned expected_rgb(int x, int y)
{
    const std::size_t column = x >= frame_width / 2 ? 1 : 0;
    const std::size_t row = y >= frame_height / 2 ? 1 : 0;
    return quadrant_colors[row * 2 + column];
}

#ifdef LOGIC_TEST_X11_CLOSE
std::unique_ptr<Display, decltype(&XCloseDisplay)> observer(nullptr, XCloseDisplay);
Window x11_window = None;

bool verify_x11_frame(Display* display, Window window)
{
    const auto destroy_image = [](XImage* image)
    {
        XDestroyImage(image);
    };
    const std::unique_ptr<XImage, decltype(destroy_image)> image(
        XGetImage(display, window, 0, 0, frame_width, frame_height, AllPlanes, ZPixmap),
        destroy_image);
    if (!image || !image->red_mask || !image->green_mask || !image->blue_mask)
    {
        return false;
    }
    const auto red_shift = std::countr_zero(image->red_mask);
    const auto green_shift = std::countr_zero(image->green_mask);
    const auto blue_shift = std::countr_zero(image->blue_mask);
    if ((image->red_mask >> red_shift) != 0xff || (image->green_mask >> green_shift) != 0xff ||
        (image->blue_mask >> blue_shift) != 0xff)
    {
        return false;
    }
    for (int y = 0; y < frame_height; ++y)
    {
        for (int x = 0; x < frame_width; ++x)
        {
            const auto pixel = XGetPixel(image.get(), x, y);
            const auto rgb = (((pixel & image->red_mask) >> red_shift) << 16) |
                             (((pixel & image->green_mask) >> green_shift) << 8) |
                             ((pixel & image->blue_mask) >> blue_shift);
            if (rgb != expected_rgb(x, y))
            {
                std::cerr << "X server pixel mismatch at " << x << ',' << y << '\n';
                return false;
            }
        }
    }
    std::cout << "XGetImage verified all " << frame_width * frame_height
              << " pixels of the guest frame\n"
              << std::flush;
    return true;
}

bool verify_frame_and_send_x11_close(SDL_Window* window)
{
    const auto properties = SDL_GetWindowProperties(window);
    const auto xid = SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    auto* const owner = static_cast<Display*>(
        SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr));
    if (!owner || xid <= 0)
    {
        return false;
    }
    XSync(owner, False);
    observer.reset(XOpenDisplay(DisplayString(owner)));
    if (!observer)
    {
        return false;
    }
    auto* const sender = observer.get();
    x11_window = static_cast<Window>(xid);
    XWindowAttributes attributes{};
    if (!XGetWindowAttributes(sender, x11_window, &attributes) ||
        attributes.map_state != IsViewable || attributes.width != frame_width ||
        attributes.height != frame_height || !verify_x11_frame(sender, x11_window))
    {
        return false;
    }
    XSelectInput(sender, x11_window, StructureNotifyMask);
    const auto protocols = XInternAtom(sender, "WM_PROTOCOLS", True);
    const auto delete_window = XInternAtom(sender, "WM_DELETE_WINDOW", True);
    if (protocols == None || delete_window == None)
    {
        return false;
    }
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = x11_window;
    event.xclient.message_type = protocols;
    event.xclient.format = 32;
    event.xclient.data.l[0] = static_cast<long>(delete_window);
    event.xclient.data.l[1] = CurrentTime;
    if (!XSendEvent(sender, x11_window, False, NoEventMask, &event))
    {
        return false;
    }
    XSync(sender, False);
    std::cout << "Independent X11 connection sent WM_DELETE_WINDOW through the X server\n"
              << std::flush;
    return true;
}
#endif

bool verify_frame_and_request_close(SDL_Window* native, std::string_view driver)
{
    if (driver == "x11")
    {
#ifdef LOGIC_TEST_X11_CLOSE
        return verify_frame_and_send_x11_close(native);
#else
        std::cerr << "Native X11 fixture requires an SDL_X11 build\n";
        return false;
#endif
    }
    auto* const surface = SDL_GetWindowSurface(native);
    if (!surface)
    {
        return false;
    }
    for (const int y : {0, frame_height - 1})
    {
        for (const int x : {0, frame_width - 1})
        {
            Uint8 red = 0;
            Uint8 green = 0;
            Uint8 blue = 0;
            if (!SDL_ReadSurfacePixel(surface, x, y, &red, &green, &blue, nullptr) ||
                ((static_cast<unsigned>(red) << 16) | (static_cast<unsigned>(green) << 8) | blue) !=
                    expected_rgb(x, y))
            {
                return false;
            }
        }
    }
    SDL_Event unrelated{};
    unrelated.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    SDL_Event close{};
    close.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = SDL_GetWindowID(native);
    return SDL_PushEvent(&unrelated) && SDL_PushEvent(&close);
}

} // namespace

MaccompatWindow* open_fixture_window(const char* title, int width, int height)
{
    auto* const window = logic_compat_window_open(title, width, height);
    if (!window)
    {
        return nullptr;
    }
    int count = 0;
    auto** const windows = SDL_GetWindows(&count);
    auto* const native = windows && count == 1 ? windows[0] : nullptr;
    SDL_free(windows);
    int actual_width = 0;
    int actual_height = 0;
    if (!native || !SDL_GetWindowSize(native, &actual_width, &actual_height) ||
        actual_width != MACCOMPAT_FIXTURE_WINDOW_WIDTH ||
        actual_height != MACCOMPAT_FIXTURE_WINDOW_HEIGHT ||
        std::string_view(SDL_GetWindowTitle(native)) != MACCOMPAT_FIXTURE_WINDOW_TITLE ||
        (SDL_GetWindowFlags(native) & SDL_WINDOW_HIDDEN) != 0)
    {
        logic_compat_window_destroy(window);
        return nullptr;
    }
    fixture_id = SDL_GetWindowID(native);
    const std::string_view driver(SDL_GetCurrentVideoDriver());
    if (fixture_id == 0)
    {
        logic_compat_window_destroy(window);
        return nullptr;
    }
    std::cout << "SDL " << driver << " created the Mach-O fixture's shown " << actual_width << 'x'
              << actual_height << " window\n"
              << std::flush;
    return window;
}

int present_and_close_fixture_window(MaccompatWindow* window, const unsigned char* pixels,
                                     size_t byte_count, size_t row_bytes)
{
    if (!logic_compat_window_present_rgba(window, pixels, byte_count, row_bytes))
    {
        return 0;
    }
    ++frames_presented;
    auto* const native = SDL_GetWindowFromID(fixture_id);
    return native && verify_frame_and_request_close(native, SDL_GetCurrentVideoDriver()) ? 1 : 0;
}

void destroy_fixture_window(MaccompatWindow* window)
{
    const bool still_open = fixture_id != 0 && SDL_GetWindowFromID(fixture_id) != nullptr;
    logic_compat_window_destroy(window);
    destroyed = still_open && (SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0;
#ifdef LOGIC_TEST_X11_CLOSE
    if (observer)
    {
        XEvent event{};
        XSync(observer.get(), False);
        const bool notified =
            XCheckTypedWindowEvent(observer.get(), x11_window, DestroyNotify, &event) != 0;
        destroyed = destroyed && notified;
        observer.reset();
        if (notified)
        {
            std::cout << "X server delivered DestroyNotify for the fixture window\n" << std::flush;
        }
    }
#endif
}

bool fixture_window_completed()
{
    return frames_presented == 1 && destroyed;
}
