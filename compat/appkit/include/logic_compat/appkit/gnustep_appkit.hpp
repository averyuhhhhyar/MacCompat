// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>

namespace logic_compat::appkit
{

// Call once, before NSApplication exists: contains GNUstep's AppKit inside
// this process and teaches its nib loading the NIBArchive format.
void prepare();

// NSApplicationMain for guests on GNUstep's AppKit. It reads the bundle of the
// executable named by set_application_executable and loads its main nib.
int application_main(int argc, const char** argv);

void set_application_executable(const std::filesystem::path& executable);

[[nodiscard]] double seconds_since_last_input(std::int32_t state, std::uint32_t event) noexcept;

} // namespace logic_compat::appkit
