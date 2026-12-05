// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/window.hpp>

#include <utility>

namespace logic_compat::appkit
{
namespace
{

Window* active_window = nullptr;

} // namespace

Window::Window(std::string title, int width, int height)
    : title_(std::move(title)), width_(width), height_(height)
{
    if (active_window || width <= 0 || height <= 0)
    {
        return;
    }
    class_ = logic_compat_objc_allocate(nullptr, "NSWindow", 0);
    if (!class_)
    {
        return;
    }
    if (!logic_compat_objc_add_method(class_, logic_compat_objc_selector("orderFront:"),
                                      reinterpret_cast<MaccompatObjcImp>(order_front),
                                      "v24@0:8@16") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("isVisible"),
                                      reinterpret_cast<MaccompatObjcImp>(is_visible), "c16@0:8") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("close"),
                                      reinterpret_cast<MaccompatObjcImp>(close), "v16@0:8"))
    {
        logic_compat_objc_dispose_class(std::exchange(class_, nullptr));
        return;
    }
    logic_compat_objc_register(class_);
    receiver_ = logic_compat_objc_create_instance(class_, 0);
    if (!receiver_)
    {
        logic_compat_objc_dispose_class(std::exchange(class_, nullptr));
        return;
    }
    active_window = this;
}

Window::~Window()
{
    if (active_window == this)
    {
        close(receiver_, nullptr);
        active_window = nullptr;
    }
    logic_compat_objc_dispose_object(receiver_);
    logic_compat_objc_dispose_class(class_);
}

MaccompatObject Window::receiver() const noexcept
{
    return receiver_;
}

int Window::wait_for_close(int timeout_ms) const
{
    return logic_compat_window_wait(native_, timeout_ms);
}

void Window::order_front(MaccompatObject self, MaccompatSelector, MaccompatObject)
{
    if (active_window && active_window->receiver_ == self && !active_window->native_)
    {
        active_window->native_ = logic_compat_window_open(
            active_window->title_.c_str(), active_window->width_, active_window->height_);
    }
}

signed char Window::is_visible(MaccompatObject self, MaccompatSelector)
{
    return active_window && active_window->receiver_ == self && active_window->native_ ? 1 : 0;
}

void Window::close(MaccompatObject self, MaccompatSelector)
{
    if (active_window && active_window->receiver_ == self && active_window->native_)
    {
        logic_compat_window_destroy(std::exchange(active_window->native_, nullptr));
    }
}

} // namespace logic_compat::appkit
