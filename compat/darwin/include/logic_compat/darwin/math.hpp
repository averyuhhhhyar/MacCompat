// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

namespace logic_compat::darwin
{

[[nodiscard]] auto power(f64 base, f64 exponent) noexcept -> f64;
[[nodiscard]] auto classify_double(f64 value) noexcept -> int;

} // namespace logic_compat::darwin
