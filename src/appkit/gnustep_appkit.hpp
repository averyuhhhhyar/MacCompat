// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <deque>
#include <filesystem>
#include <string>
#include <vector>

namespace logic_compat::appkit
{

// Registers the AppKit classes implemented on the GNU runtime (NSApplication
// and NSWorkspace, each with only the methods listed in
// docs/research/host-frameworks.md) and appends their symbols, NSApp and
// NSApplicationMain. `names` owns the generated symbol spellings.
void append_gnustep_appkit(std::vector<macho::HostSymbol>& symbols, std::deque<std::string>& names);

// The executable whose bundle NSApplicationMain reads.
void set_application_executable(const std::filesystem::path& executable);

} // namespace logic_compat::appkit
