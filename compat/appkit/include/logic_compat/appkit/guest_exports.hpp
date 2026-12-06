// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

#include <span>

namespace logic_compat::appkit
{

struct GuestExports
{
    std::span<const macho::HostSymbol> appkit;
    std::span<const macho::HostSymbol> core_graphics;
    std::span<const macho::HostSymbol> carbon;
    std::span<const macho::HostSymbol> image_io;
    std::span<const macho::HostSymbol> core_foundation;
    std::span<const macho::HostSymbol> core_services;
};

// The lists refer to process-lifetime storage.
[[nodiscard]] GuestExports guest_exports() noexcept;

} // namespace logic_compat::appkit
