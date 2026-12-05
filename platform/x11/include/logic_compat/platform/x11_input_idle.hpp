// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace logic_compat::platform
{

void prepare_x11_input_idle() noexcept;
[[nodiscard]] double x11_input_idle_seconds() noexcept;

} // namespace logic_compat::platform
