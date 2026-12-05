// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/application.hpp>
#include <logic_compat/appkit/window.hpp>

#include <utility>

namespace logic_compat::appkit
{
namespace
{

Application* active_application = nullptr;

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
                                     reinterpret_cast<MaccompatObjcImp>(stop), "v24@0:8@16"))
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
    }
}

bool Application::registered() const noexcept
{
    return receiver_ != nullptr;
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
    while (!app->stop_requested_)
    {
        const int event = app->window_.wait_for_close(1000);
        if (event == MACCOMPAT_WINDOW_ERROR)
        {
            break;
        }
        if (event == MACCOMPAT_WINDOW_CLOSE_REQUESTED)
        {
            Window::perform_close(app->window_.receiver(), nullptr, nullptr);
        }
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
