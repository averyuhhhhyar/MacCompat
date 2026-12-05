// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>

namespace logic_compat::runtime
{

// The canonical path NSApplicationMain uses to find the bundle.
void set_main_executable(const std::filesystem::path& path);

// Called once before any image is registered. argv[0] names the guest
// executable; Foundation must report these arguments, not the launcher's.
void prepare_guest_process(int argc, char** argv);

} // namespace logic_compat::runtime
