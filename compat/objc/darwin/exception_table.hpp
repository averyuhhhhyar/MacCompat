// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <span>

namespace logic_compat::objc::darwin::detail
{
struct SingleTypeTable
{
    usize size = 0;
    // From the last four bytes to the guest GOT slot; zero if no action uses it.
    i32 slot_displacement = 0;
};

[[nodiscard]] SingleTypeTable single_type_table(std::span<const std::byte> bytes, u32 code_size);

// Number of bytes safe to copy into a location-independent catch-all/cleanup
// LSDA for the host personality. Zero means unsupported or malformed.
[[nodiscard]] usize catchall_table_size(std::span<const std::byte> bytes, u32 code_size);
} // namespace logic_compat::objc::darwin::detail
