// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

#include <string>

namespace logic_compat::application_services
{

[[nodiscard]] auto image() -> macho::HostImage;

// Set during guest setup, before guest code can query its process name.
void set_guest_process_display_name(std::string name);

} // namespace logic_compat::application_services
