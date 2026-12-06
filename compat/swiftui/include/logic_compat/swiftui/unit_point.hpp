// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace logic_compat::swiftui
{

struct UnitPoint
{
    double x;
    double y;
};

// The Intel guest consumes x in the low 64 bits of xmm0 and y in those of xmm1.
[[nodiscard]] auto unit_point_center() noexcept -> UnitPoint;

} // namespace logic_compat::swiftui
