// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

#include <span>

namespace logic_compat::macho
{

struct CompactUnwindRecord
{
    u32 start_offset;
    u32 end_offset;
    u32 encoding;
    // Image-relative references, not dereferenced or validated against a mapping.
    std::optional<u32> personality_slot_offset{};
    std::optional<u32> lsda_offset{};
};

// Looks up an adjusted, Mach-header-relative PC in __unwind_info. The half-open
// record range is image-relative; diagnostic offsets are section-relative.
// The encoding is raw, including zero (no unwind) and DWARF references.
[[nodiscard]] auto find_compact_unwind_record(std::span<const std::byte> section, u64 pc_offset)
    -> std::expected<std::optional<CompactUnwindRecord>, ParseError>;

} // namespace logic_compat::macho
