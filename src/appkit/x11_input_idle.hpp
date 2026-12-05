// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace logic_compat::appkit
{

void prepare_x11_input_idle() noexcept;
[[nodiscard]] double seconds_since_last_input(std::int32_t state, std::uint32_t event) noexcept;

} // namespace logic_compat::appkit
