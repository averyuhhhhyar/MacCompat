// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../src/coregraphics/draw_context.hpp"

#include <limits>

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
        CGContextClipToRect(outer, {{1, 1}, {1, 1}});
        CGContextTranslateCTM(outer, 1, 1);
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

TEST(GraphicsState, NestedRectClipsIntersectAndRestoreInLowerLeftCoordinates)
{
    std::array<Pixel, 12> pixels{};
    DrawContext draw(reinterpret_cast<unsigned char*>(&pixels), 4, 3);
    const auto context = DrawContext::current();
    constexpr CGRect client{{0, 0}, {4, 3}};
    CGContextSetRGBFillColor(context, 0, 0, 1, 1);
    CGContextFillRect(context, client);

    CGContextSaveGState(context);
    CGContextClipToRect(context, {{3, 3}, {-2, -3}});
    CGContextSaveGState(context);
    CGContextClipToRect(context, {{-5, 1}, {7, 17}});
    CGContextSetRGBFillColor(context, 1, 0, 0, 1);
    CGContextFillRect(context, client);

    CGContextRestoreGState(context);
    CGContextSetRGBFillColor(context, 0, 1, 0, 1);
    CGContextFillRect(context, {{0, 0}, {4, 1}});
    CGContextRestoreGState(context);
    CGContextSetRGBFillColor(context, 1, 1, 0, 1);
    CGContextFillRect(context, {{3, 0}, {1, 3}});

    constexpr Pixel blue{0, 0, 255, 255}, red{255, 0, 0, 255}, green{0, 255, 0, 255},
        yellow{255, 255, 0, 255};
    const std::array expected{blue, red,    blue, yellow, blue,  red,
                              blue, yellow, blue, green,  green, yellow};
    EXPECT_EQ(pixels, expected);
}

TEST(GraphicsState, EmptyOrUnsupportedClipsStayEmptyUntilRestore)
{
    constexpr double large = std::numeric_limits<double>::max();
    const std::array clips{CGRect{{0, 0}, {0, 1}},
                           CGRect{{1, 0}, {1, 1}},
                           CGRect{{large, large}, {large, large}},
                           CGRect{{0.5, 0}, {1, 1}},
                           CGRect{{0, 0}, {1, std::numeric_limits<double>::infinity()}},
                           CGRect{{std::numeric_limits<double>::quiet_NaN(), 0}, {1, 1}}};
    Pixel pixel{0, 0, 0, 255};
    DrawContext draw(pixel.data(), 1, 1);
    const auto context = DrawContext::current();
    CGContextSetRGBFillColor(context, 1, 0, 0, 1);
    for (const auto clip : clips)
    {
        CGContextSaveGState(context);
        CGContextClipToRect(context, clip);
        CGContextClipToRect(context, unit_rect);
        CGContextFillRect(context, unit_rect);
        EXPECT_EQ(pixel, (Pixel{0, 0, 0, 255}));
        CGContextRestoreGState(context);
    }
    CGContextFillRect(context, unit_rect);
    EXPECT_EQ(pixel, (Pixel{255, 0, 0, 255}));
}

TEST(GraphicsState, TranslatesNewGeometryAndRestoresTheDeviceClipAndOffset)
{
    using Row = std::array<Pixel, 5>;
    std::array<Row, 4> pixels{};
    DrawContext draw(reinterpret_cast<unsigned char*>(&pixels), 5, 4);
    const auto context = DrawContext::current();
    constexpr CGRect client{{0, 0}, {5, 4}};
    CGContextSetRGBFillColor(context, 0, 0, 1, 1);
    CGContextFillRect(context, client);

    CGContextTranslateCTM(context, 1, 1);
    CGContextClipToRect(context, {{0, 0}, {3, 2}});
    CGContextSaveGState(context);
    CGContextTranslateCTM(context, 2, -1);
    CGContextSetRGBFillColor(context, 0, 1, 0, 1);
    CGContextFillRect(context, {{-1, 0}, {3, 4}});
    CGContextClipToRect(context, {{-1, 1}, {1, 2}});
    CGContextSetRGBFillColor(context, 1, 0, 0, 1);
    CGContextFillRect(context, {{-3, 0}, client.size});

    CGContextRestoreGState(context);
    CGContextSetRGBFillColor(context, 1, 1, 0, 1);
    CGContextFillRect(context, {{-1, 0}, {2, 1}});

    constexpr Pixel blue{0, 0, 255, 255}, red{255, 0, 0, 255}, green{0, 255, 0, 255},
        yellow{255, 255, 0, 255};
    const std::array expected{Row{blue, blue, blue, blue, blue}, Row{blue, blue, red, green, blue},
                              Row{blue, yellow, red, green, blue},
                              Row{blue, blue, blue, blue, blue}};
    EXPECT_EQ(pixels, expected);
}

TEST(GraphicsState, InvalidTranslationLeavesBothCoordinatesUnchanged)
{
    Pixel pixel{0, 0, 0, 255};
    DrawContext draw(pixel.data(), 1, 1);
    const auto context = DrawContext::current();
    constexpr double large = std::numeric_limits<double>::max();
    CGContextTranslateCTM(context, large, 0);
    CGContextTranslateCTM(context, large, 1);
    CGContextTranslateCTM(context, 0.5, 1);
    CGContextTranslateCTM(context, -large, std::numeric_limits<double>::quiet_NaN());
    CGContextTranslateCTM(context, -std::numeric_limits<double>::infinity(), 1);
    CGContextSetRGBFillColor(context, 1, 0, 0, 1);
    CGContextFillRect(context, {{-large, 0}, {1, 1}});
    EXPECT_EQ(pixel, (Pixel{255, 0, 0, 255}));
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
