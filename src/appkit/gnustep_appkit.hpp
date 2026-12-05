// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>

namespace logic_compat::appkit
{

// NSApplicationMain for guests on GNUstep's AppKit. It reads the bundle of the
// executable named by set_application_executable and loads a NIBArchive main
// nib itself, since GNUstep cannot read that format.
int application_main(int argc, const char** argv);

void set_application_executable(const std::filesystem::path& executable);

} // namespace logic_compat::appkit
