// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string_view>

namespace logic_compat
{

void initialize_logging();
void log_error(std::string_view message);

} // namespace logic_compat
