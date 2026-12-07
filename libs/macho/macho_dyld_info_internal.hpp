// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/fixups.hpp>

#include <span>

namespace logic_compat::macho::detail
{

// Discovery uses this only to plan provider lifetimes. Staging validates all fixup streams.
bool has_classic_weak_writes(std::span<const std::byte> slice, const Inspection& image);
// Whether a chained image imports through the weak-lookup ordinal, with or without a slot.
bool has_chained_weak_lookups(std::span<const std::byte> slice, const Inspection& image);

// Normalizes LC_DYLD_INFO rebase, bind and lazy-bind opcodes into the records
// used for chained fixups. slice is the selected architecture slice. Lazy
// binds are returned with the other binds and replace the rebase of their slot.
std::expected<ChainedFixups, ParseError> decode_dyld_info(std::span<const std::byte> slice,
                                                          const Inspection& image);

} // namespace logic_compat::macho::detail
