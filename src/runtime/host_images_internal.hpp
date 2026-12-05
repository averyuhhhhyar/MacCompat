// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>

namespace logic_compat::runtime
{

// The canonical path NSApplicationMain uses to find the bundle.
void set_main_executable(const std::filesystem::path& path);

} // namespace logic_compat::runtime
