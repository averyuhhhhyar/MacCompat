// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <string>
#include <utility>
#include <vector>

namespace logic_compat::runtime
{

// System images provided by this process rather than by Mach-O files.
// The host-image tables in gnustep_images.cpp define the supported exports.
// The returned span is valid for the life of the process.
[[nodiscard]] auto host_images() -> std::span<const macho::HostImage>;

// A TAPI text stub (file name and contents) per host image, listing what a
// guest can link against.
[[nodiscard]] auto host_image_stubs() -> std::vector<std::pair<std::string, std::string>>;

// The macho::MissingLazyHandler for guests: logs the symbol, its importing image
// and the expected provider as a critical error, then aborts the process.
[[noreturn]] void missing_lazy_import_called(const macho::MissingLazyImport& import) noexcept;

// Registers each file image's Objective-C metadata (sending +load) and runs
// its initializers, dependencies first, then calls the executable's LC_MAIN
// entry inside an autorelease pool. Guest C++ exit handlers run before the pool
// drains; handlers registered during pool teardown run before return. On normal
// return, admitted worker key destructors may run alongside process handlers;
// later native thread exits do not call back into this guest. The graph must stay
// alive afterwards: registered classes are never unregistered.
[[nodiscard]] auto run_main(const macho::BoundGraph& bound, int argc, char** argv)
    -> std::expected<int, macho::ParseError>;

} // namespace logic_compat::runtime
