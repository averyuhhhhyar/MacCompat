// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <span>
#include <string_view>
#include <type_traits>

namespace logic_compat::macho
{

struct HostSymbol
{
    // Mach-O spelling, including the leading underscore of C symbols.
    std::string_view name;
    uptr address;
    // Bytes a bind addend may address. Zero permits only a zero addend.
    usize size = 0;
};

template <typename Function>
[[nodiscard]] auto host_function(std::string_view name, Function* target) -> HostSymbol
{
    static_assert(std::is_function_v<Function>, "data exports must specify their slot size");
    return {name, reinterpret_cast<uptr>(target), 0};
}

// A dependency supplied by the embedding process instead of a Mach-O file.
// It satisfies a regular or weak load command whose path equals install_name
// when no file for that path exists under the dependency root. Names and
// symbol storage are borrowed for the duration of bind_graph; the addresses
// must stay valid while the bound images can run.
struct HostImage
{
    std::string_view install_name;
    std::span<const HostSymbol> symbols;
    // Consulted for a name that `symbols` does not list, for images backed by
    // a native library. Returns 0 for an unknown name. A resolved symbol has
    // no known size, so it accepts only a zero addend.
    uptr (*resolve)(std::string_view name, void* context) = nullptr;
    void* context = nullptr;
    // Accept the load command only. A deferred image has no exports or
    // resolver, and imports against it are rejected even when weak.
    bool deferred = false;
};

} // namespace logic_compat::macho
