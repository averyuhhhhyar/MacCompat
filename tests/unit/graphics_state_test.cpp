// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/coregraphics/draw_context.hpp"

#include <gtest/gtest.h>

namespace
{

using logic_compat::coregraphics::DrawContext;
using Pixel = std::array<unsigned char, 4>;
constexpr CGRect unit_rect{{0, 0}, {1, 1}};

TEST(GraphicsState, RestoresOnlyTheActiveContext)
{
    Pixel outer_pixel{0, 0, 0, 255};
    Pixel inner_pixel{0, 0, 0, 255};
    DrawContext outer_draw(outer_pixel.data(), 1, 1);
    const auto outer = DrawContext::current();
    CGContextSetRGBFillColor(outer, 1, 0, 0, 1);
    CGContextSaveGState(outer);
    CGContextSetRGBFillColor(outer, 0, 1, 0, 1);
    CGContextFillRect(outer, unit_rect);
    {
        DrawContext inner_draw(inner_pixel.data(), 1, 1);
        const auto inner = DrawContext::current();
        CGContextSetRGBFillColor(inner, 0, 0, 1, 1);
        CGContextRestoreGState(inner);
        CGContextRestoreGState(outer);
        CGContextFillRect(inner, unit_rect);
    }
    EXPECT_EQ(inner_pixel, (Pixel{0, 0, 255, 255}));
    CGContextFillRect(outer, unit_rect);
    EXPECT_EQ(outer_pixel, (Pixel{0, 255, 0, 255}));
    CGContextRestoreGState(outer);
    EXPECT_EQ(outer_pixel, (Pixel{0, 255, 0, 255}));
    CGContextFillRect(outer, unit_rect);
    EXPECT_EQ(outer_pixel, (Pixel{255, 0, 0, 255}));
}

TEST(GraphicsStateDeathTest, AllSupportedLevelsCanBeRestoredAfterOverflowIsRejected)
{
    Pixel pixel{0, 0, 0, 255};
    DrawContext draw(pixel.data(), 1, 1);
    const auto context = DrawContext::current();
    for (int i = 0; i < 64; ++i)
    {
        CGContextSetRGBFillColor(context, i / 255.0, 1, 0, 1);
        CGContextSaveGState(context);
    }
    EXPECT_DEATH(CGContextSaveGState(context), "graphics state stack exhausted");
    for (int i = 63; i >= 0; --i)
    {
        CGContextRestoreGState(context);
        CGContextFillRect(context, unit_rect);
        EXPECT_EQ(pixel, (Pixel{static_cast<unsigned char>(i), 255, 0, 255}));
    }
}

} // namespace
