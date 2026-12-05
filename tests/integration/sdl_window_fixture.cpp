// SPDX-License-Identifier: GPL-3.0-or-later
#include "sdl_window_fixture.hpp"

#include "../fixtures/macho_window_fixture.h"

#include <array>
#include <iostream>
#include <string_view>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_surface.h>
#include <SDL3/SDL_video.h>

#ifdef LOGIC_TEST_X11_CLOSE
#include <bit>
#include <chrono>
#include <memory>
#include <thread>

#include <SDL3/SDL_properties.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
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

unsigned expected_rgb(int x, int y, bool after_space)
{
    const std::size_t column = x >= frame_width / 2 ? 1 : 0;
    const std::size_t row = y >= frame_height / 2 ? 1 : 0;
    const auto quadrant = row * 2 + column;
    return after_space && quadrant == 0 ? MACCOMPAT_FIXTURE_RGB_AFTER_SPACE
                                        : quadrant_colors[quadrant];
}

#ifdef LOGIC_TEST_X11_CLOSE
std::unique_ptr<Display, decltype(&XCloseDisplay)> observer(nullptr, XCloseDisplay);
Window x11_window = None;

bool verify_x11_frame(Display* display, Window window, bool after_space, bool waiting = false,
                      unsigned long expected_pid = 0)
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
    unsigned long drawn_pid = 0;
    for (int y = 0; y < frame_height; ++y)
    {
        for (int x = 0; x < frame_width; ++x)
        {
            const auto pixel = XGetPixel(image.get(), x, y);
            const auto rgb = (((pixel & image->red_mask) >> red_shift) << 16) |
                             (((pixel & image->green_mask) >> green_shift) << 8) |
                             ((pixel & image->blue_mask) >> blue_shift);
            if (expected_pid && y == frame_height - 1 && x < 2)
            {
                if (rgb > 0xffff)
                {
                    return false;
                }
                drawn_pid |= rgb << (16 * x);
            }
            else if (rgb != expected_rgb(x, y, after_space))
            {
                if (!waiting)
                {
                    std::cerr << "X server pixel mismatch at " << x << ',' << y << '\n';
                }
                return false;
            }
        }
    }
    if (expected_pid)
    {
        if (drawn_pid != expected_pid)
        {
            return false;
        }
        std::cout << "XGetImage decoded guest getpid() = " << drawn_pid
                  << ", matching launcher PID and _NET_WM_PID\n";
    }
    std::cout << "XGetImage verified all " << frame_width * frame_height
              << (after_space ? " pixels after guest received Space\n" : " initial pixels\n")
              << std::flush;
    return true;
}

bool send_x11_space(Display* sender, Window root)
{
    const auto code = XKeysymToKeycode(sender, XK_space);
    if (code == 0)
    {
        return false;
    }
    XSetInputFocus(sender, x11_window, RevertToParent, CurrentTime);
    XEvent event{};
    event.xkey.display = sender;
    event.xkey.type = KeyPress;
    event.xkey.window = x11_window;
    event.xkey.root = root;
    event.xkey.same_screen = True;
    event.xkey.keycode = code;
    if (!XSendEvent(sender, x11_window, False, KeyPressMask, &event))
    {
        return false;
    }
    event.xkey.type = KeyRelease;
    if (!XSendEvent(sender, x11_window, False, KeyReleaseMask, &event))
    {
        return false;
    }
    XSync(sender, False);
    std::cout << "Independent X11 connection sent Space KeyPress and KeyRelease\n" << std::flush;
    return true;
}

bool observe_x11_window(SDL_Window* window, int width, int height, XWindowAttributes& attributes)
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
    if (!observer)
    {
        observer.reset(XOpenDisplay(DisplayString(owner)));
        x11_window = static_cast<Window>(xid);
        if (observer)
        {
            XSelectInput(observer.get(), x11_window, StructureNotifyMask);
        }
    }
    if (!observer || x11_window != static_cast<Window>(xid))
    {
        return false;
    }
    return XGetWindowAttributes(observer.get(), x11_window, &attributes) &&
           attributes.map_state == IsViewable && attributes.width == width &&
           attributes.height == height;
}

bool send_x11_close(Display* sender)
{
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

bool guest_owns_window(Display* display, Window window, Atom pid_atom, unsigned long guest_pid)
{
    Atom type = None;
    int format = 0;
    unsigned long count = 0;
    unsigned long remaining = 0;
    unsigned char* data = nullptr;
    const auto result = XGetWindowProperty(display, window, pid_atom, 0, 1, False, XA_CARDINAL,
                                           &type, &format, &count, &remaining, &data);
    const std::unique_ptr<unsigned char, decltype(&XFree)> property(data, XFree);
    return result == Success && property && type == XA_CARDINAL && format == 32 && count == 1 &&
           remaining == 0 && *reinterpret_cast<const unsigned long*>(property.get()) == guest_pid;
}

// For clients that publish _NET_WM_PID only when a window manager asks for it.
bool window_has_class(Display* display, Window window, std::string_view instance)
{
    XClassHint hint{};
    if (!XGetClassHint(display, window, &hint))
    {
        return false;
    }
    const bool matches = hint.res_name && instance == hint.res_name;
    XFree(hint.res_name);
    XFree(hint.res_class);
    return matches;
}

Window find_guest_window(Display* display, Window root, Atom pid_atom, unsigned long guest_pid,
                         std::string_view window_class)
{
    Window reported_root = None;
    Window parent = None;
    Window* children = nullptr;
    unsigned count = 0;
    const auto result = XQueryTree(display, root, &reported_root, &parent, &children, &count);
    const std::unique_ptr<Window, decltype(&XFree)> list(children, XFree);
    if (result)
    {
        for (unsigned i = 0; i < count; ++i)
        {
            XWindowAttributes attributes{};
            if ((window_class.empty() ? guest_owns_window(display, children[i], pid_atom, guest_pid)
                                      : window_has_class(display, children[i], window_class)) &&
                XGetWindowAttributes(display, children[i], &attributes) &&
                attributes.map_state == IsViewable && attributes.width == frame_width &&
                attributes.height == frame_height)
            {
                return children[i];
            }
        }
    }
    return None;
}

bool wait_for_observation(auto action)
{
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    do
    {
        if (action())
        {
            return true;
        }
        std::this_thread::sleep_for(10ms);
    } while (std::chrono::steady_clock::now() < deadline);
    return false;
}

bool verify_frame_and_send_x11_event(SDL_Window* window, bool after_space, bool close_after_repaint)
{
    XWindowAttributes attributes{};
    if (!observe_x11_window(window, frame_width, frame_height, attributes) ||
        !verify_x11_frame(observer.get(), x11_window, after_space))
    {
        return false;
    }
    return after_space ? !close_after_repaint || send_x11_close(observer.get())
                       : send_x11_space(observer.get(), attributes.root);
}
#endif

bool queue_sdl_close()
{
    SDL_Event unrelated{};
    unrelated.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    SDL_Event close{};
    close.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
    close.window.windowID = fixture_id;
    return SDL_PushEvent(&unrelated) && SDL_PushEvent(&close);
}

bool verify_frame_and_send_event(SDL_Window* native, std::string_view driver, bool after_space,
                                 bool close_after_repaint)
{
    if (driver == "x11")
    {
#ifdef LOGIC_TEST_X11_CLOSE
        return verify_frame_and_send_x11_event(native, after_space, close_after_repaint);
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
                    expected_rgb(x, y, after_space))
            {
                return false;
            }
        }
    }
    if (!after_space)
    {
        SDL_Event space{};
        space.key.type = SDL_EVENT_KEY_DOWN;
        space.key.windowID = fixture_id;
        space.key.key = SDLK_SPACE;
        space.key.down = true;
        return SDL_PushEvent(&space);
    }
    return !close_after_repaint || queue_sdl_close();
}

SDL_Window* observe_fixture_window(int width, int height, const char* title)
{
    int count = 0;
    auto** const windows = SDL_GetWindows(&count);
    auto* const native = windows && count == 1 ? windows[0] : nullptr;
    SDL_free(windows);
    int actual_width = 0;
    int actual_height = 0;
    if (!native || !SDL_GetWindowSize(native, &actual_width, &actual_height) ||
        actual_width != width || actual_height != height ||
        std::string_view(SDL_GetWindowTitle(native)) != title ||
        (SDL_GetWindowFlags(native) & SDL_WINDOW_HIDDEN) != 0)
    {
        return nullptr;
    }
    fixture_id = SDL_GetWindowID(native);
    const std::string_view driver(SDL_GetCurrentVideoDriver());
    if (fixture_id == 0)
    {
        return nullptr;
    }
    std::cout << "SDL " << driver << " created the Mach-O fixture's shown " << actual_width << 'x'
              << actual_height << " window\n"
              << std::flush;
    return native;
}

} // namespace

#ifdef LOGIC_TEST_X11_CLOSE
bool observe_standalone_gui(unsigned long guest_pid, bool check_drawn_pid,
                            std::string_view window_class)
{
    const std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr),
                                                                     XCloseDisplay);
    if (!display)
    {
        return false;
    }
    const auto root = DefaultRootWindow(display.get());
    const auto pid_atom = XInternAtom(display.get(), "_NET_WM_PID", False);
    if (!wait_for_observation(
            [&]
            {
                x11_window =
                    find_guest_window(display.get(), root, pid_atom, guest_pid, window_class);
                return x11_window != None;
            }))
    {
        std::cerr << "External observer did not find the standalone app window\n";
        return false;
    }
    std::cout << "External X11 observer found a viewable 320x200 window for PID " << guest_pid
              << '\n'
              << std::flush;
    XSelectInput(display.get(), x11_window, StructureNotifyMask);
    const auto expected_pid = check_drawn_pid ? guest_pid : 0;
    const bool painted =
        wait_for_observation(
            [&]
            {
                return verify_x11_frame(display.get(), x11_window, false, true, expected_pid);
            }) &&
        send_x11_space(display.get(), root) &&
        wait_for_observation(
            [&]
            {
                return verify_x11_frame(display.get(), x11_window, true, true, expected_pid);
            });
    if (!send_x11_close(display.get()))
    {
        return false;
    }
    const bool closed = wait_for_observation(
        [&]
        {
            XEvent event{};
            XSync(display.get(), False);
            return XCheckTypedWindowEvent(display.get(), x11_window, DestroyNotify, &event) != 0;
        });
    std::cout << "External observer: repaint " << (painted ? "verified" : "missing")
              << ", DestroyNotify " << (closed ? "received" : "missing") << '\n'
              << std::flush;
    return painted && closed;
}
#endif

MaccompatWindow* open_fixture_window(const char* title, int width, int height)
{
    auto* const window = logic_compat_window_open(title, width, height);
    if (window && !observe_fixture_window(width, height, title))
    {
        logic_compat_window_destroy(window);
        return nullptr;
    }
    return window;
}

bool request_fixture_window_close(int width, int height, const char* title)
{
    auto* const native = observe_fixture_window(width, height, title);
    if (!native)
    {
        return false;
    }
    if (std::string_view(SDL_GetCurrentVideoDriver()) == "x11")
    {
#ifdef LOGIC_TEST_X11_CLOSE
        XWindowAttributes attributes{};
        if (!observe_x11_window(native, width, height, attributes))
        {
            return false;
        }
        std::cout << "X11 verified a viewable " << attributes.width << 'x' << attributes.height
                  << " client window\n"
                  << std::flush;
        return send_x11_close(observer.get());
#else
        return false;
#endif
    }
    return queue_sdl_close();
}

bool verify_app_fixture_frame(bool after_space)
{
    auto* const native = observe_fixture_window(frame_width, frame_height, "");
    return native &&
           verify_frame_and_send_event(native, SDL_GetCurrentVideoDriver(), after_space, false);
}

int present_fixture_frame(MaccompatWindow* window, const unsigned char* pixels, size_t byte_count,
                          size_t row_bytes)
{
    if (!logic_compat_window_present_rgba(window, pixels, byte_count, row_bytes))
    {
        return 0;
    }
    ++frames_presented;
    auto* const native = SDL_GetWindowFromID(fixture_id);
    return frames_presented <= 2 && native &&
                   verify_frame_and_send_event(native, SDL_GetCurrentVideoDriver(),
                                               frames_presented == 2, true)
               ? 1
               : 0;
}

void destroy_fixture_window(MaccompatWindow* window)
{
    const bool still_open = fixture_id != 0 && SDL_GetWindowFromID(fixture_id) != nullptr;
    logic_compat_window_destroy(window);
    destroyed = verify_fixture_window_destroyed() && still_open;
}

bool verify_fixture_window_destroyed()
{
    bool closed = fixture_id != 0 && (SDL_WasInit(SDL_INIT_VIDEO) & SDL_INIT_VIDEO) == 0;
#ifdef LOGIC_TEST_X11_CLOSE
    if (observer)
    {
        XEvent event{};
        XSync(observer.get(), False);
        const bool notified =
            XCheckTypedWindowEvent(observer.get(), x11_window, DestroyNotify, &event) != 0;
        closed = closed && notified;
        observer.reset();
        if (notified)
        {
            std::cout << "X server delivered DestroyNotify for the fixture window\n" << std::flush;
        }
    }
#endif
    return closed;
}

bool fixture_window_completed()
{
    return frames_presented == 2 && destroyed;
}
