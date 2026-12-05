// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/gui/window.h>
#include <logic_compat/objc/runtime.h>

#include <string>

namespace logic_compat::appkit
{

// Main-thread owner for the single supported NSWindow. The borrowed Objective-C
// receiver supports orderFront:, isVisible and close; do not dispose it directly.
class Window
{
  public:
    Window(std::string title, int width, int height);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    [[nodiscard]] MaccompatObject receiver() const noexcept;
    [[nodiscard]] int wait_for_close(int timeout_ms) const;

  private:
    static void order_front(MaccompatObject self, MaccompatSelector, MaccompatObject sender);
    static signed char is_visible(MaccompatObject self, MaccompatSelector);
    static void close(MaccompatObject self, MaccompatSelector);

    std::string title_;
    int width_;
    int height_;
    MaccompatClass class_ = nullptr;
    MaccompatObject receiver_ = nullptr;
    MaccompatWindow* native_ = nullptr;
};

} // namespace logic_compat::appkit
