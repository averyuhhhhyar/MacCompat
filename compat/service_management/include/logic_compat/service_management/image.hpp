// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

namespace logic_compat::service_management
{

[[nodiscard]] auto image() -> macho::HostImage;

} // namespace logic_compat::service_management
