// SPDX-License-Identifier: GPL-3.0-or-later
#include "draw_context.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace
{

thread_local CGContextRef current_context = nullptr;

bool integral(double value)
{
    return std::isfinite(value) && std::trunc(value) == value;
}

CGContext::Clip intersect_rect(CGContext::Clip clip, CGRect rect)
{
    if (!integral(rect.origin.x) || !integral(rect.origin.y) || !integral(rect.size.width) ||
        !integral(rect.size.height))
    {
        return {};
    }
    const auto edge = [](double value, int lower, int upper)
    {
        return static_cast<int>(
            std::clamp(value, static_cast<double>(lower), static_cast<double>(upper)));
    };
    const double x2 = rect.origin.x + rect.size.width;
    const double y2 = rect.origin.y + rect.size.height;
    return {edge(std::min(rect.origin.x, x2), clip.left, clip.right),
            edge(std::min(rect.origin.y, y2), clip.bottom, clip.top),
            edge(std::max(rect.origin.x, x2), clip.left, clip.right),
            edge(std::max(rect.origin.y, y2), clip.bottom, clip.top)};
}

} // namespace

namespace logic_compat::coregraphics
{

DrawContext::DrawContext(unsigned char* pixels, int width, int height)
    : context_{pixels, width, height, {{0, 0, width, height}}},
      previous_(std::exchange(current_context, &context_))
{
}

DrawContext::~DrawContext()
{
    current_context = previous_;
}

CGContextRef DrawContext::current() noexcept
{
    return current_context;
}

} // namespace logic_compat::coregraphics

void CGContextSaveGState(CGContextRef context)
{
    if (!context || context != current_context)
    {
        return;
    }
    if (context->depth == context->saved_states.size())
    {
        std::fputs("CoreGraphics: graphics state stack exhausted\n", stderr);
        std::abort();
    }
    context->saved_states[context->depth++] = context->state;
}

void CGContextRestoreGState(CGContextRef context)
{
    if (context && context == current_context && context->depth != 0)
    {
        context->state = context->saved_states[--context->depth];
    }
}

void CGContextClipToRect(CGContextRef context, CGRect rect)
{
    if (context && context == current_context)
    {
        context->state.clip = intersect_rect(context->state.clip, rect);
    }
}

void CGContextSetRGBFillColor(CGContextRef context, double red, double green, double blue,
                              double alpha)
{
    if (!context || context != current_context)
    {
        return;
    }
    const auto in_range = [](double value)
    {
        return value >= 0.0 && value <= 1.0;
    };
    if (!in_range(red) || !in_range(green) || !in_range(blue) || !in_range(alpha))
    {
        context->state.color = {};
        return;
    }
    const auto byte = [](double value)
    {
        return static_cast<unsigned char>(value * 255 + 0.5);
    };
    context->state.color = {byte(red), byte(green), byte(blue), byte(alpha)};
}

void CGContextFillRect(CGContextRef context, CGRect rect)
{
    if (!context || context != current_context || context->state.color[3] == 0 ||
        rect.size.width <= 0 || rect.size.height <= 0)
    {
        return;
    }
    const auto [left, bottom, right, top] = intersect_rect(context->state.clip, rect);
    if (left == right || bottom == top)
    {
        return;
    }
    const auto& color = context->state.color;
    const auto pitch = static_cast<std::size_t>(context->width) * color.size();
    const int alpha = color[3];
    for (int y = bottom; y < top; ++y)
    {
        auto* pixel = context->pixels + static_cast<std::size_t>(context->height - 1 - y) * pitch +
                      static_cast<std::size_t>(left) * color.size();
        for (int x = left; x < right; ++x)
        {
            if (alpha == 255)
            {
                pixel = std::ranges::copy(color, pixel).out;
                continue;
            }
            for (std::size_t channel = 0; channel < 3; ++channel)
            {
                const int weighted = color[channel] * alpha + pixel[channel] * (255 - alpha);
                pixel[channel] = static_cast<unsigned char>((weighted + 127) / 255);
            }
            pixel += color.size();
        }
    }
}
