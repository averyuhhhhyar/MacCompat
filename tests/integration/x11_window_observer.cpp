// SPDX-License-Identifier: GPL-3.0-or-later
// A separate X11 client that checks a guest's window from outside its
// process: finds the 320 x 200 window, reads every pixel of the four-quadrant
// frame, sends Space and reads the repainted frame, then asks the window to
// close and waits for it to be destroyed.
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <thread>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

namespace
{

constexpr int frame_width = 320;
constexpr int frame_height = 200;
// Top-left, top-right, bottom-left, bottom-right; then top-left after Space.
constexpr std::array<unsigned long, 4> quadrant_colors{0xe02145, 0x158f32, 0x174ac2, 0xe9b01c};
constexpr unsigned long top_left_after_space = 0x28cce1;

unsigned long expected_rgb(int x, int y, bool after_space)
{
    const std::size_t column = x >= frame_width / 2 ? 1 : 0;
    const std::size_t row = y >= frame_height / 2 ? 1 : 0;
    const auto quadrant = row * 2 + column;
    return after_space && quadrant == 0 ? top_left_after_space : quadrant_colors[quadrant];
}

enum class Frame
{
    initial,
    fading,
    repainted
};

bool verify_frame(Display* display, Window window, Frame frame, bool overlay)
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
            auto expected = expected_rgb(x, y, frame != Frame::initial);
            if (overlay && x >= 15 && x <= 48 && y >= 31 && y <= 64)
            {
                if (frame == Frame::initial)
                {
                    expected = x >= 17 && x <= 46 && y >= 33 && y <= 62 ? 0xffffff : 0;
                }
                else if (frame == Frame::fading)
                {
                    // The center must show a real blend of white over the
                    // repainted blue quadrant, never the previous red frame.
                    if (x == 32 && y == 48 &&
                        ((rgb >> 16) <= 0x28 || (rgb >> 16) >= 0xff || ((rgb >> 8) & 0xff) < 0xcc ||
                         (rgb & 0xff) < 0xe1))
                    {
                        return false;
                    }
                    continue;
                }
            }
            if (rgb != expected)
            {
                return false;
            }
        }
    }
    if (frame == Frame::fading)
    {
        std::cout << "XGetImage verified a partially transparent shape frame\n" << std::flush;
    }
    else
    {
        std::cout << "XGetImage verified all " << frame_width * frame_height
                  << (frame == Frame::initial ? " initial pixels\n"
                                              : " pixels after guest received Space\n")
                  << std::flush;
    }
    return true;
}

bool send_space(Display* sender, Window root, Window window)
{
    const auto code = XKeysymToKeycode(sender, XK_space);
    if (code == 0)
    {
        return false;
    }
    XSetInputFocus(sender, window, RevertToParent, CurrentTime);
    XEvent event{};
    event.xkey.display = sender;
    event.xkey.type = KeyPress;
    event.xkey.window = window;
    event.xkey.root = root;
    event.xkey.same_screen = True;
    event.xkey.keycode = code;
    if (!XSendEvent(sender, window, False, KeyPressMask, &event))
    {
        return false;
    }
    event.xkey.type = KeyRelease;
    if (!XSendEvent(sender, window, False, KeyReleaseMask, &event))
    {
        return false;
    }
    XSync(sender, False);
    std::cout << "Independent X11 connection sent Space KeyPress and KeyRelease\n" << std::flush;
    return true;
}

bool send_close(Display* sender, Window window)
{
    const auto protocols = XInternAtom(sender, "WM_PROTOCOLS", True);
    const auto delete_window = XInternAtom(sender, "WM_DELETE_WINDOW", True);
    if (protocols == None || delete_window == None)
    {
        return false;
    }
    XEvent event{};
    event.xclient.type = ClientMessage;
    event.xclient.window = window;
    event.xclient.message_type = protocols;
    event.xclient.format = 32;
    event.xclient.data.l[0] = static_cast<long>(delete_window);
    event.xclient.data.l[1] = CurrentTime;
    if (!XSendEvent(sender, window, False, NoEventMask, &event))
    {
        return false;
    }
    XSync(sender, False);
    std::cout << "Independent X11 connection sent WM_DELETE_WINDOW through the X server\n"
              << std::flush;
    return true;
}

bool owned_by(Display* display, Window window, Atom pid_atom, unsigned long pid)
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
           remaining == 0 && *reinterpret_cast<const unsigned long*>(property.get()) == pid;
}

// For clients that publish _NET_WM_PID only when a window manager asks for it.
bool has_class(Display* display, Window window, std::string_view instance)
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

Window find_window(Display* display, Window root, unsigned long pid, std::string_view window_class,
                   auto matches)
{
    const auto pid_atom = XInternAtom(display, "_NET_WM_PID", False);
    Window reported_root = None;
    Window parent = None;
    Window* children = nullptr;
    unsigned count = 0;
    Window found = None;
    // A dismissed panel can be destroyed between XQueryTree and the property reads.
    XGrabServer(display);
    const auto result = XQueryTree(display, root, &reported_root, &parent, &children, &count);
    const std::unique_ptr<Window, decltype(&XFree)> list(children, XFree);
    for (unsigned i = 0; result && i < count; ++i)
    {
        XWindowAttributes attributes{};
        if ((window_class.empty() ? owned_by(display, children[i], pid_atom, pid)
                                  : has_class(display, children[i], window_class)) &&
            XGetWindowAttributes(display, children[i], &attributes) &&
            attributes.map_state == IsViewable && matches(children[i], attributes))
        {
            found = children[i];
            break;
        }
    }
    XUngrabServer(display);
    XFlush(display);
    return found;
}

bool within_three_seconds(auto action)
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

bool wait_for_window_close(Display* display, Window window, bool unmap_is_enough = false)
{
    return within_three_seconds(
        [&]
        {
            XEvent event{};
            XSync(display, False);
            return XCheckTypedWindowEvent(display, window, DestroyNotify, &event) != 0 ||
                   (unmap_is_enough &&
                    XCheckTypedWindowEvent(display, window, UnmapNotify, &event) != 0);
        });
}

bool click(Display* display, Window window, int x, int y)
{
    const auto root = DefaultRootWindow(display);
    XEvent event{};
    auto& button = event.xbutton;
    button.display = display;
    button.window = window;
    button.root = root;
    button.same_screen = True;
    button.x = x;
    button.y = y;
    Window child = None;
    if (!XTranslateCoordinates(display, window, root, x, y, &button.x_root, &button.y_root, &child))
    {
        return false;
    }
    XWarpPointer(display, None, window, 0, 0, 0, 0, x, y);
    button.button = Button1;
    button.type = ButtonPress;
    if (!XSendEvent(display, window, False, ButtonPressMask, &event))
    {
        return false;
    }
    button.type = ButtonRelease;
    button.state = Button1Mask;
    const bool sent = XSendEvent(display, window, False, ButtonReleaseMask, &event);
    XFlush(display);
    return sent;
}

Window wait_for_title(Display* display, unsigned long pid, std::string_view window_class,
                      std::string_view title)
{
    const auto matches = [&](Window candidate, const XWindowAttributes&)
    {
        XTextProperty name{};
        XGetWMName(display, candidate, &name);
        const std::unique_ptr<unsigned char, decltype(&XFree)> text(name.value, XFree);
        return text && name.format == 8 &&
               title == std::string_view(reinterpret_cast<const char*>(text.get()), name.nitems);
    };
    Window window = None;
    within_three_seconds(
        [&]
        {
            window = find_window(display, DefaultRootWindow(display), pid, window_class, matches);
            return window != None;
        });
    return window;
}

bool observe_hello(Display* display, unsigned long pid, std::string_view window_class)
{
    const Window main = wait_for_title(display, pid, window_class, "Hello App");
    if (!main)
    {
        std::cerr << "No mapped Hello App window\n";
        return false;
    }
    XSelectInput(display, main, StructureNotifyMask);
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (!click(display, main, 150, 79))
        {
            return false;
        }
        const Window alert = wait_for_title(display, pid, window_class, "Alert");
        if (!alert)
        {
            std::cerr << "No mapped alert after the click\n";
            return false;
        }
        XSelectInput(display, alert, StructureNotifyMask);
        XWindowAttributes panel{};
        if (!XGetWindowAttributes(display, alert, &panel) ||
            !click(display, alert, panel.width - 40, panel.height - 20) ||
            !wait_for_window_close(display, alert, true))
        {
            std::cerr << "OK did not dismiss the alert\n";
            return false;
        }
    }
    if (!send_close(display, main) || !wait_for_window_close(display, main))
    {
        std::cerr << "Could not close Hello App's last window\n";
        return false;
    }
    std::cout << "Opened and dismissed Hello App's modal twice; last window closed\n";
    return true;
}

bool observe(unsigned long pid, std::string_view window_class, bool overlay, bool hello)
{
    const std::unique_ptr<Display, decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr),
                                                                     XCloseDisplay);
    if (!display)
    {
        std::cerr << "External observer cannot open the X display\n";
        return false;
    }
    if (hello)
    {
        return observe_hello(display.get(), pid, window_class);
    }
    const auto root = DefaultRootWindow(display.get());
    Window window = None;
    if (!within_three_seconds(
            [&]
            {
                window = find_window(display.get(), root, pid, window_class,
                                     [](Window, const XWindowAttributes& attributes)
                                     {
                                         return attributes.width == frame_width &&
                                                attributes.height == frame_height;
                                     });
                return window != None;
            }))
    {
        std::cerr << "External observer did not find the application's window\n";
        return false;
    }
    std::cout << "External X11 observer found a viewable 320x200 window for PID " << pid << '\n'
              << std::flush;
    XSelectInput(display.get(), window, StructureNotifyMask);
    const bool painted =
        within_three_seconds(
            [&]
            {
                return verify_frame(display.get(), window, Frame::initial, overlay);
            }) &&
        send_space(display.get(), root, window) &&
        (!overlay || within_three_seconds(
                         [&]
                         {
                             return verify_frame(display.get(), window, Frame::fading, true);
                         })) &&
        within_three_seconds(
            [&]
            {
                return verify_frame(display.get(), window, Frame::repainted, overlay);
            });
    if (!send_close(display.get(), window))
    {
        return false;
    }
    const bool closed = wait_for_window_close(display.get(), window);
    std::cout << "External observer: repaint " << (painted ? "verified" : "missing")
              << ", DestroyNotify " << (closed ? "received" : "missing") << '\n'
              << std::flush;
    return painted && closed;
}

} // namespace

int main(int argc, char** argv)
{
    const bool overlay = argc == 5 && std::string_view(argv[4]) == "--opacity-overlay";
    const bool hello = argc == 5 && std::string_view(argv[4]) == "--hello-app";
    const bool by_class = (argc == 4 || overlay || hello) &&
                          std::string_view(argv[2]) == "--window-class" && *argv[3];
    if (argc != 2 && !by_class)
    {
        std::cerr << "Usage: x11-window-observer APPLICATION_PID [--window-class NAME "
                     "[--opacity-overlay|--hello-app]]\n"
                     "Without a class the window is matched by _NET_WM_PID.\n";
        return EXIT_FAILURE;
    }
    const std::string_view input(argv[1]);
    unsigned long pid = 0;
    const auto end = input.data() + input.size();
    const auto parsed = std::from_chars(input.data(), end, pid);
    if (parsed.ec != std::errc{} || parsed.ptr != end || pid == 0)
    {
        std::cerr << "Invalid application PID\n";
        return EXIT_FAILURE;
    }
    return observe(pid, by_class ? argv[3] : "", overlay, hello) ? EXIT_SUCCESS : EXIT_FAILURE;
}
