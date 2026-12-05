// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/coregraphics/context.h>

#include <array>
#include <cstddef>

struct CGContext
{
    using FillColor = std::array<unsigned char, 4>;

    unsigned char* pixels;
    int width;
    int height;
    FillColor color{0, 0, 0, 255};
    std::array<FillColor, 64> saved_colors{};
    std::size_t depth = 0;
};

namespace logic_compat::coregraphics
{

// Borrows width * height opaque RGBA8 pixels for one synchronous draw.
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
