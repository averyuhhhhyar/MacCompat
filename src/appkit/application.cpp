// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/application.hpp>
#include <logic_compat/appkit/window.hpp>

#include "../coregraphics/draw_context.hpp"

#include <utility>

namespace logic_compat::appkit
{
namespace
{

Application* active_application = nullptr;

MaccompatObjcWord key_down_type(MaccompatObject, MaccompatSelector)
{
    return 10; // NSEventTypeKeyDown
}

unsigned short space_key_code(MaccompatObject, MaccompatSelector)
{
    return 0x31; // Darwin virtual key code for Space
}

} // namespace

Application::Application(Window& window) : window_(window)
{
    if (active_application || !window_.registered())
    {
        return;
    }
    class_ = logic_compat_objc_allocate(nullptr, "NSApplication", 0);
    if (!class_)
    {
        return;
    }
    if (logic_compat_objc_add_class_method(class_, logic_compat_objc_selector("sharedApplication"),
                                           reinterpret_cast<MaccompatObjcImp>(shared_application),
                                           "@16@0:8") &&
        logic_compat_objc_add_method(class_, logic_compat_objc_selector("run"),
                                     reinterpret_cast<MaccompatObjcImp>(run), "v16@0:8") &&
        logic_compat_objc_add_method(class_, logic_compat_objc_selector("stop:"),
                                     reinterpret_cast<MaccompatObjcImp>(stop), "v24@0:8@16") &&
        register_key_event() && register_graphics_context())
    {
        logic_compat_objc_register(class_);
        receiver_ = logic_compat_objc_create_instance(class_, 0);
    }
    if (receiver_)
    {
        active_application = this;
    }
    else
    {
        logic_compat_objc_dispose_object(std::exchange(graphics_receiver_, nullptr));
        logic_compat_objc_dispose_class(std::exchange(graphics_class_, nullptr));
        logic_compat_objc_dispose_class(std::exchange(event_class_, nullptr));
        logic_compat_objc_dispose_class(std::exchange(class_, nullptr));
    }
}

Application::~Application()
{
    if (active_application == this)
    {
        active_application = nullptr;
        logic_compat_objc_dispose_object(receiver_);
        logic_compat_objc_dispose_class(class_);
        logic_compat_objc_dispose_class(event_class_);
        logic_compat_objc_dispose_object(graphics_receiver_);
        logic_compat_objc_dispose_class(graphics_class_);
    }
}

bool Application::register_graphics_context()
{
    graphics_class_ = logic_compat_objc_allocate(nullptr, "NSGraphicsContext", 0);
    if (!graphics_class_ ||
        !logic_compat_objc_add_class_method(
            graphics_class_, logic_compat_objc_selector("currentContext"),
            reinterpret_cast<MaccompatObjcImp>(current_graphics_context), "@16@0:8") ||
        !logic_compat_objc_add_method(graphics_class_, logic_compat_objc_selector("CGContext"),
                                      reinterpret_cast<MaccompatObjcImp>(cg_context),
                                      "^{CGContext=}16@0:8"))
    {
        return false;
    }
    logic_compat_objc_register(graphics_class_);
    graphics_receiver_ = logic_compat_objc_create_instance(graphics_class_, 0);
    return graphics_receiver_ != nullptr;
}

MaccompatObject Application::current_graphics_context(MaccompatObject self, MaccompatSelector)
{
    return active_application &&
                   reinterpret_cast<MaccompatClass>(self) == active_application->graphics_class_ &&
                   coregraphics::DrawContext::current()
               ? active_application->graphics_receiver_
               : nullptr;
}

CGContextRef Application::cg_context(MaccompatObject self, MaccompatSelector)
{
    return active_application && self == active_application->graphics_receiver_
               ? coregraphics::DrawContext::current()
               : nullptr;
}

bool Application::register_key_event()
{
    event_class_ = logic_compat_objc_allocate(nullptr, "NSEvent", 0);
    if (!event_class_ ||
        !logic_compat_objc_add_method(event_class_, logic_compat_objc_selector("type"),
                                      reinterpret_cast<MaccompatObjcImp>(key_down_type),
                                      "Q16@0:8") ||
        !logic_compat_objc_add_method(event_class_, logic_compat_objc_selector("keyCode"),
                                      reinterpret_cast<MaccompatObjcImp>(space_key_code),
                                      "S16@0:8"))
    {
        return false;
    }
    logic_compat_objc_register(event_class_);
    return true;
}

void Application::dispatch_space()
{
    if (const auto event = logic_compat_objc_create_instance(event_class_, 0))
    {
        window_.key_down(event);
        logic_compat_objc_dispose_object(event);
    }
}

bool Application::registered() const noexcept
{
    return receiver_ != nullptr;
}

MaccompatObject Application::receiver() const noexcept
{
    return receiver_;
}

MaccompatObject Application::shared_application(MaccompatObject self, MaccompatSelector)
{
    return active_application &&
                   reinterpret_cast<MaccompatClass>(self) == active_application->class_
               ? active_application->receiver_
               : nullptr;
}

void Application::run(MaccompatObject self, MaccompatSelector)
{
    auto* const app = active_application;
    if (!app || self != app->receiver_ || app->running_)
    {
        return;
    }
    app->running_ = true;
    app->stop_requested_ = false;
    app->window_.display_if_needed();
    while (!app->stop_requested_)
    {
        MaccompatWindowKey key{};
        const int event = logic_compat_window_wait_event(app->window_.native_, 1000, &key);
        if (event == MACCOMPAT_WINDOW_ERROR)
        {
            break;
        }
        if (event == MACCOMPAT_WINDOW_CLOSE_REQUESTED)
        {
            Window::perform_close(app->window_.receiver(), nullptr, nullptr);
        }
        else if (event == MACCOMPAT_WINDOW_KEY_DOWN && key == MACCOMPAT_WINDOW_KEY_SPACE)
        {
            app->dispatch_space();
        }
        app->window_.display_if_needed();
    }
    app->running_ = false;
}

void Application::stop(MaccompatObject self, MaccompatSelector, MaccompatObject)
{
    if (active_application && self == active_application->receiver_ && active_application->running_)
    {
        active_application->stop_requested_ = true;
    }
}

} // namespace logic_compat::appkit
