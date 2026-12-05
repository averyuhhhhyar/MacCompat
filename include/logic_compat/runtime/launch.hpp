// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <string>
#include <utility>
#include <vector>

namespace logic_compat::runtime
{

// System images implemented by this process rather than by Mach-O files:
// libobjc, and the parts of libSystem, Foundation and AppKit listed in
// docs/research/host-frameworks.md. Valid for the life of the process.
[[nodiscard]] std::span<const macho::HostImage> host_images();

// A TAPI text stub (file name and contents) per host image, listing what a
// guest can link against. Only the GNUstep-backed runtime provides this.
[[nodiscard]] std::vector<std::pair<std::string, std::string>> host_image_stubs();

// Registers each file image's Objective-C metadata (sending +load) and runs
// its initializers, dependencies first, then calls the executable's LC_MAIN
// entry inside an autorelease pool and returns its status. The graph must
// stay alive afterwards: registered classes are never unregistered.
[[nodiscard]] std::expected<int, macho::ParseError> run_main(const macho::BoundGraph& bound,
                                                             int argc, char** argv);

} // namespace logic_compat::runtime
