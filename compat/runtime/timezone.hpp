// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

#include <vector>

namespace logic_compat::runtime
{
char* guest_getenv(const char* name) noexcept;
void begin_timezone();
void end_timezone() noexcept;
void append_timezone_symbols(std::vector<macho::HostSymbol>& system);
} // namespace logic_compat::runtime
