// SPDX-License-Identifier: GPL-3.0-or-later
#include "draw_context.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace
{

thread_local CGContextRef current_context = nullptr;

bool integral(double value)
{
    return std::isfinite(value) && std::trunc(value) == value;
}

} // namespace

namespace logic_compat::coregraphics
{

DrawContext::DrawContext(unsigned char* pixels, int width, int height)
    : context_{pixels, width, height}, previous_(std::exchange(current_context, &context_))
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
    context->opaque_fill = alpha == 1.0 && in_range(red) && in_range(green) && in_range(blue);
    if (context->opaque_fill)
    {
        const auto byte = [](double value)
        {
            return static_cast<unsigned char>(value * 255 + 0.5);
        };
        context->color = {byte(red), byte(green), byte(blue), 255};
    }
}

void CGContextFillRect(CGContextRef context, CGRect rect)
{
    if (!context || context != current_context || !context->opaque_fill ||
        !integral(rect.origin.x) || !integral(rect.origin.y) || !integral(rect.size.width) ||
        !integral(rect.size.height) || rect.size.width <= 0 || rect.size.height <= 0)
    {
        return;
    }
    const auto clip = [](double value, int limit)
    {
        return static_cast<int>(std::clamp(value, 0.0, static_cast<double>(limit)));
    };
    const int left = clip(rect.origin.x, context->width);
    const int right = clip(rect.origin.x + rect.size.width, context->width);
    const int bottom = clip(rect.origin.y, context->height);
    const int top = clip(rect.origin.y + rect.size.height, context->height);
    const auto pitch = static_cast<std::size_t>(context->width) * context->color.size();
    for (int y = bottom; y < top; ++y)
    {
        auto* pixel = context->pixels + static_cast<std::size_t>(context->height - 1 - y) * pitch +
                      static_cast<std::size_t>(left) * context->color.size();
        for (int x = left; x < right; ++x)
        {
            pixel = std::ranges::copy(context->color, pixel).out;
        }
    }
}
