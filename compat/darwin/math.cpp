// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/math.hpp>

#include <cerrno>
#include <cmath>

namespace logic_compat::darwin
{

auto power(f64 base, f64 exponent) noexcept -> f64
{
    // Darwin's Intel pow signals floating-point exceptions without reporting
    // Linux math errno. Keep the hardware flags raised by the host call.
    const int previous_errno = errno;
    const auto result = std::pow(base, exponent);
    errno = previous_errno;
    return result;
}

} // namespace logic_compat::darwin
