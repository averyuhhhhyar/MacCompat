// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>
#include <logic_compat/gui/window.h>
#include <logic_compat/objc/runtime.h>

#include <memory>
#include <string>

namespace logic_compat::appkit
{

// Main-thread owner of the NSWindow class and its single supported instance.
class Window
{
  public:
    // Registers the class without allocating a receiver.
    Window();
    // Creates an initialized, host-owned receiver for callers that supply geometry.
    Window(std::string title, int width, int height);
    ~Window();
    Window(const Window&) = delete;
    Window& operator=(const Window&) = delete;

    // Borrows the current receiver, if any. Guest release invalidates the borrow.
    [[nodiscard]] MaccompatObject receiver() const noexcept;
    [[nodiscard]] bool registered() const noexcept;
    [[nodiscard]] int wait_for_close(int timeout_ms) const;
    [[nodiscard]] bool present_rgba(const unsigned char* pixels, size_t byte_count,
                                    size_t row_bytes) const;

  private:
    friend class Application;

    void register_class();
    bool register_view_class();
    static MaccompatObject allocate(MaccompatObject self, MaccompatSelector);
    static MaccompatObject initialize(MaccompatObject self, MaccompatSelector, CGRect rect,
                                      unsigned long style, unsigned long backing,
                                      signed char defer);
    static void release(MaccompatObject self, MaccompatSelector);
    static void order_front(MaccompatObject self, MaccompatSelector, MaccompatObject sender);
    static signed char is_visible(MaccompatObject self, MaccompatSelector);
    static signed char make_first_responder(MaccompatObject self, MaccompatSelector,
                                            MaccompatObject responder);
    void key_down(MaccompatObject event);
    static MaccompatObject content_view(MaccompatObject self, MaccompatSelector);
    static void set_content_view(MaccompatObject self, MaccompatSelector, MaccompatObject view);
    static CGRect view_bounds(MaccompatObject self, MaccompatSelector);
    static void set_needs_display(MaccompatObject self, MaccompatSelector, signed char flag);
    void display_if_needed();
    static void set_delegate(MaccompatObject self, MaccompatSelector, MaccompatObject delegate);
    static void perform_close(MaccompatObject self, MaccompatSelector, MaccompatObject sender);
    static void close(MaccompatObject self, MaccompatSelector);

    std::string title_;
    int width_ = 0;
    int height_ = 0;
    MaccompatClass class_ = nullptr;
    MaccompatClass view_class_ = nullptr;
    MaccompatObject receiver_ = nullptr;
    MaccompatObject delegate_ = nullptr;
    MaccompatObject first_responder_ = nullptr;
    MaccompatObject content_view_ = nullptr; // Guest owns the attached view.
    MaccompatWindow* native_ = nullptr;
    std::unique_ptr<unsigned char[]> backing_;
    bool drawing_ = false;
    bool dispatching_close_ = false;
    bool needs_display_ = false;
};

} // namespace logic_compat::appkit
