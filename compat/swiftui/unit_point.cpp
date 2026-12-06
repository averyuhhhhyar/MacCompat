// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/swiftui/unit_point.hpp>

#include <cstddef>
#include <type_traits>

#if !defined(__x86_64__) || !defined(__LP64__)
#error This getter requires the x86_64 LP64 aggregate return convention.
#endif

namespace logic_compat::swiftui
{

static_assert(std::is_trivial_v<UnitPoint> && std::is_standard_layout_v<UnitPoint>);
static_assert(sizeof(UnitPoint) == 16 && alignof(UnitPoint) == 8 && offsetof(UnitPoint, y) == 8);

auto unit_point_center() noexcept -> UnitPoint
{
    return {.x = 0.5, .y = 0.5};
}

} // namespace logic_compat::swiftui
