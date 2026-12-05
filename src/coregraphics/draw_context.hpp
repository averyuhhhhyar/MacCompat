// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>

#include <array>

struct CGContext
{
    unsigned char* pixels;
    int width;
    int height;
    std::array<unsigned char, 4> color{0, 0, 0, 255};
    bool opaque_fill = true;
};

namespace logic_compat::coregraphics
{

// Borrows width * height RGBA8 pixels for one synchronous draw.
class DrawContext
{
  public:
    DrawContext(unsigned char* pixels, int width, int height);
    ~DrawContext();
    DrawContext(const DrawContext&) = delete;
    DrawContext& operator=(const DrawContext&) = delete;

    [[nodiscard]] static CGContextRef current() noexcept;

  private:
    CGContext context_;
    CGContextRef previous_;
};

} // namespace logic_compat::coregraphics
