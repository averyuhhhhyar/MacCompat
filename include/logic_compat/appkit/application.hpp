// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>
#include <logic_compat/objc/runtime.h>

#include <optional>
#include <string>

namespace logic_compat::appkit
{

class Window;

// Main-thread NSApplication singleton. The window owner must outlive it.
class Application
{
  public:
    explicit Application(Window& window);
    Application(Window& window, std::string principal_name);
    ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    [[nodiscard]] bool registered() const noexcept;
    [[nodiscard]] MaccompatObject receiver() const noexcept;
    // A bound provider slot must remain writable until unbound or destruction.
    void bind_nsapp_slot(MaccompatObject* slot);
    static int application_main(int argc, const char** argv);

  private:
    void register_classes();
    static MaccompatObject shared_application(MaccompatObject self, MaccompatSelector);
    static void finish_launching(MaccompatObject self, MaccompatSelector);
    static void run(MaccompatObject self, MaccompatSelector);
    static void stop(MaccompatObject self, MaccompatSelector, MaccompatObject sender);
    bool register_key_event();
    bool register_graphics_context();
    static MaccompatObject current_graphics_context(MaccompatObject self, MaccompatSelector);
    static CGContextRef cg_context(MaccompatObject self, MaccompatSelector);
    void dispatch_space();

    Window& window_;
    std::optional<std::string> principal_name_;
    MaccompatClass class_ = nullptr;
    MaccompatClass event_class_ = nullptr;
    MaccompatClass graphics_class_ = nullptr;
    MaccompatObject graphics_receiver_ = nullptr;
    MaccompatObject receiver_ = nullptr;
    MaccompatObject* nsapp_slot_ = nullptr;
    bool main_called_ = false;
    bool finished_launching_ = false;
    bool run_failed_ = false;
    bool running_ = false;
    bool stop_requested_ = false;
};

} // namespace logic_compat::appkit
