// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/mapping.hpp>
#include <logic_compat/types.hpp>

#include <cstddef>
#include <expected>
#include <optional>
#include <vector>

namespace logic_compat::macho::detail
{

// The pointers borrow the bound mapping. A thread's copy must have the same
// address modulo alignment as template_start, including a possible nonzero residue.
struct IntelTlvLayout
{
    const std::byte* template_start;
    usize template_size;
    usize alignment;
    std::vector<std::byte*> descriptors;
};

[[nodiscard]] auto inspect_intel_tlv_layout(const Inspection& image, const MappedImage& mapping,
                                            uptr bootstrap_address)
    -> std::expected<std::optional<IntelTlvLayout>, ParseError>;

} // namespace logic_compat::macho::detail
