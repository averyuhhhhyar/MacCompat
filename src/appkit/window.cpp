// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/window.hpp>

#include <utility>

namespace logic_compat::appkit
{
namespace
{

Window* active_window = nullptr;

} // namespace

Window::Window()
{
    register_class();
}

void Window::register_class()
{
    if (active_window)
    {
        return;
    }
    class_ = logic_compat_objc_allocate(nullptr, "NSWindow", 0);
    if (!class_)
    {
        return;
    }
    if (!logic_compat_objc_add_class_method(class_, logic_compat_objc_selector("alloc"),
                                            reinterpret_cast<MaccompatObjcImp>(allocate),
                                            "@16@0:8") ||
        !logic_compat_objc_add_method(
            class_, logic_compat_objc_selector("initWithContentRect:styleMask:backing:defer:"),
            reinterpret_cast<MaccompatObjcImp>(initialize),
            "@68@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16Q48Q56c64") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("release"),
                                      reinterpret_cast<MaccompatObjcImp>(release), "v16@0:8") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("orderFront:"),
                                      reinterpret_cast<MaccompatObjcImp>(order_front),
                                      "v24@0:8@16") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("isVisible"),
                                      reinterpret_cast<MaccompatObjcImp>(is_visible), "c16@0:8") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("contentView"),
                                      reinterpret_cast<MaccompatObjcImp>(content_view),
                                      "@16@0:8") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("setContentView:"),
                                      reinterpret_cast<MaccompatObjcImp>(set_content_view),
                                      "v24@0:8@16") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("makeFirstResponder:"),
                                      reinterpret_cast<MaccompatObjcImp>(make_first_responder),
                                      "c24@0:8@16") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("setDelegate:"),
                                      reinterpret_cast<MaccompatObjcImp>(set_delegate),
                                      "v24@0:8@16") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("performClose:"),
                                      reinterpret_cast<MaccompatObjcImp>(perform_close),
                                      "v24@0:8@16") ||
        !logic_compat_objc_add_method(class_, logic_compat_objc_selector("close"),
                                      reinterpret_cast<MaccompatObjcImp>(close), "v16@0:8") ||
        !register_view_class())
    {
        logic_compat_objc_dispose_class(std::exchange(view_class_, nullptr));
        logic_compat_objc_dispose_class(std::exchange(class_, nullptr));
        return;
    }
    logic_compat_objc_register(class_);
    active_window = this;
}

bool Window::register_view_class()
{
    view_class_ = logic_compat_objc_allocate(nullptr, "NSView", 0);
    if (!view_class_ || !logic_compat_objc_add_method(
                            view_class_, logic_compat_objc_selector("setNeedsDisplay:"),
                            reinterpret_cast<MaccompatObjcImp>(set_needs_display), "v20@0:8c16"))
    {
        return false;
    }
    logic_compat_objc_register(view_class_);
    return true;
}

Window::Window(std::string title, int width, int height) : title_(std::move(title))
{
    if (width <= 0 || height <= 0)
    {
        return;
    }
    register_class();
    if (!registered())
    {
        return;
    }
    if (!allocate(reinterpret_cast<MaccompatObject>(class_), nullptr))
    {
        logic_compat_objc_dispose_class(std::exchange(view_class_, nullptr));
        logic_compat_objc_dispose_class(std::exchange(class_, nullptr));
        active_window = nullptr;
        return;
    }
    width_ = width;
    height_ = height;
}

Window::~Window()
{
    if (active_window == this)
    {
        release(receiver_, nullptr);
        active_window = nullptr;
    }
    logic_compat_objc_dispose_class(class_);
    logic_compat_objc_dispose_class(view_class_);
}

MaccompatObject Window::receiver() const noexcept
{
    return receiver_;
}

bool Window::registered() const noexcept
{
    return class_ != nullptr;
}

int Window::wait_for_close(int timeout_ms) const
{
    return logic_compat_window_wait(native_, timeout_ms);
}

bool Window::present_rgba(const unsigned char* pixels, size_t byte_count, size_t row_bytes) const
{
    return logic_compat_window_present_rgba(native_, pixels, byte_count, row_bytes) != 0;
}

void Window::order_front(MaccompatObject self, MaccompatSelector, MaccompatObject)
{
    if (active_window && active_window->receiver_ == self && active_window->width_ > 0 &&
        !active_window->native_)
    {
        active_window->native_ = logic_compat_window_open(
            active_window->title_.c_str(), active_window->width_, active_window->height_);
        active_window->needs_display_ = active_window->content_view_ != nullptr;
    }
}

MaccompatObject Window::allocate(MaccompatObject self, MaccompatSelector)
{
    if (!active_window || reinterpret_cast<MaccompatClass>(self) != active_window->class_ ||
        active_window->receiver_)
    {
        return nullptr;
    }
    active_window->receiver_ = logic_compat_objc_create_instance(active_window->class_, 0);
    return active_window->receiver_;
}

MaccompatObject Window::initialize(MaccompatObject self, MaccompatSelector, ContentRect rect,
                                   unsigned long style, unsigned long backing, signed char defer)
{
    static_assert(sizeof(ContentRect) == 32 && sizeof(unsigned long) == 8);
    if (!active_window || !self || active_window->receiver_ != self || active_window->width_ != 0)
    {
        return nullptr;
    }
    constexpr unsigned long titled_closable = 3;
    constexpr unsigned long buffered = 2;
    constexpr double max_dimension = 8192;
    const auto valid_dimension = [](double value)
    {
        return value >= 1 && value <= max_dimension &&
               value == static_cast<double>(static_cast<int>(value));
    };
    if (style != titled_closable || backing != buffered || defer != 1 || rect.x != 0 ||
        rect.y != 0 || !valid_dimension(rect.width) || !valid_dimension(rect.height))
    {
        release(self, nullptr);
        return nullptr;
    }
    active_window->width_ = static_cast<int>(rect.width);
    active_window->height_ = static_cast<int>(rect.height);
    return self;
}

void Window::release(MaccompatObject self, MaccompatSelector)
{
    if (active_window && self && active_window->receiver_ == self)
    {
        close(self, nullptr);
        active_window->delegate_ = nullptr;
        active_window->first_responder_ = nullptr;
        active_window->content_view_ = nullptr;
        active_window->needs_display_ = false;
        logic_compat_objc_dispose_object(std::exchange(active_window->receiver_, nullptr));
        active_window->width_ = 0;
        active_window->height_ = 0;
    }
}

signed char Window::is_visible(MaccompatObject self, MaccompatSelector)
{
    return active_window && active_window->receiver_ == self && active_window->native_ ? 1 : 0;
}

signed char Window::make_first_responder(MaccompatObject self, MaccompatSelector,
                                         MaccompatObject responder)
{
    auto* const window = active_window;
    if (!window || !self || self != window->receiver_ ||
        (responder && !logic_compat_objc_lookup_typed_imp(
                          responder, logic_compat_objc_selector("keyDown:"), "v24@0:8@16")))
    {
        return 0;
    }
    window->first_responder_ = responder;
    return 1;
}

void Window::key_down(MaccompatObject event)
{
    using KeyDown = void (*)(MaccompatObject, MaccompatSelector, MaccompatObject);
    const auto selector = logic_compat_objc_selector("keyDown:");
    if (const auto method = reinterpret_cast<KeyDown>(
            logic_compat_objc_lookup_typed_imp(first_responder_, selector, "v24@0:8@16")))
    {
        method(first_responder_, selector, event);
    }
}

MaccompatObject Window::content_view(MaccompatObject self, MaccompatSelector)
{
    return active_window && self == active_window->receiver_ ? active_window->content_view_
                                                             : nullptr;
}

void Window::set_content_view(MaccompatObject self, MaccompatSelector, MaccompatObject view)
{
    auto* const window = active_window;
    if (!window || !self || self != window->receiver_ || view == window->content_view_ ||
        (view && logic_compat_objc_lookup_typed_imp(
                     view, logic_compat_objc_selector("setNeedsDisplay:"), "v20@0:8c16") !=
                     reinterpret_cast<MaccompatObjcImp>(set_needs_display)))
    {
        return;
    }
    if (window->first_responder_ == window->content_view_)
    {
        window->first_responder_ = nullptr;
    }
    window->content_view_ = view;
    window->needs_display_ = view != nullptr;
}

void Window::set_needs_display(MaccompatObject self, MaccompatSelector, signed char flag)
{
    if (active_window && self && self == active_window->content_view_)
    {
        active_window->needs_display_ = flag != 0;
    }
}

void Window::display_if_needed()
{
    if (!native_ || !std::exchange(needs_display_, false))
    {
        return;
    }
    using DrawRect = void (*)(MaccompatObject, MaccompatSelector, ContentRect);
    const auto selector = logic_compat_objc_selector("drawRect:");
    if (const auto draw = reinterpret_cast<DrawRect>(logic_compat_objc_lookup_typed_imp(
            content_view_, selector, "v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16")))
    {
        draw(content_view_, selector,
             {0, 0, static_cast<double>(width_), static_cast<double>(height_)});
    }
}

void Window::set_delegate(MaccompatObject self, MaccompatSelector, MaccompatObject delegate)
{
    if (active_window && self && self == active_window->receiver_)
    {
        active_window->delegate_ = delegate;
    }
}

void Window::perform_close(MaccompatObject self, MaccompatSelector, MaccompatObject)
{
    auto* const window = active_window;
    if (!window || self != window->receiver_ || !window->native_ || window->dispatching_close_)
    {
        return;
    }
    using ShouldClose = signed char (*)(MaccompatObject, MaccompatSelector, MaccompatObject);
    const auto selector = logic_compat_objc_selector("windowShouldClose:");
    const auto delegate = window->delegate_;
    const auto should_close = reinterpret_cast<ShouldClose>(
        logic_compat_objc_lookup_typed_imp(delegate, selector, "c24@0:8@16"));
    window->dispatching_close_ = true;
    const bool allowed = !should_close || should_close(delegate, selector, self) != 0;
    // The callback may close and reopen the window, or release the receiver.
    // In either case the request must not close the replacement window.
    if (std::exchange(window->dispatching_close_, false) && allowed)
    {
        close(self, nullptr);
    }
}

void Window::close(MaccompatObject self, MaccompatSelector)
{
    if (active_window && active_window->receiver_ == self && active_window->native_)
    {
        active_window->dispatching_close_ = false;
        logic_compat_window_destroy(std::exchange(active_window->native_, nullptr));
    }
}

} // namespace logic_compat::appkit
