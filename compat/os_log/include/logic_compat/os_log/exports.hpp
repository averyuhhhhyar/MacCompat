// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

#include <span>

namespace logic_compat::os_log
{

[[nodiscard]] auto exports() noexcept -> std::span<const macho::HostSymbol>;

} // namespace logic_compat::os_log
