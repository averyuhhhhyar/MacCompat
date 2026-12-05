// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>
#include <logic_compat/objc/runtime.h>

namespace logic_compat::appkit
{

class Window;

// Main-thread NSApplication singleton. The window owner must outlive it.
class Application
{
  public:
    explicit Application(Window& window);
    ~Application();
    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    [[nodiscard]] bool registered() const noexcept;
    [[nodiscard]] MaccompatObject receiver() const noexcept;

  private:
    static MaccompatObject shared_application(MaccompatObject self, MaccompatSelector);
    static void run(MaccompatObject self, MaccompatSelector);
    static void stop(MaccompatObject self, MaccompatSelector, MaccompatObject sender);
    bool register_key_event();
    bool register_graphics_context();
    static MaccompatObject current_graphics_context(MaccompatObject self, MaccompatSelector);
    static CGContextRef cg_context(MaccompatObject self, MaccompatSelector);
    void dispatch_space();

    Window& window_;
    MaccompatClass class_ = nullptr;
    MaccompatClass event_class_ = nullptr;
    MaccompatClass graphics_class_ = nullptr;
    MaccompatObject graphics_receiver_ = nullptr;
    MaccompatObject receiver_ = nullptr;
    bool running_ = false;
    bool stop_requested_ = false;
};

} // namespace logic_compat::appkit
