// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

namespace logic_compat::macho
{

struct ChainedImport
{
    std::string symbol;
    std::int32_t library_ordinal;
    bool weak_import;
    std::int64_t addend;
    // Selected by a classic weak-bind stream; an explicit ordinal -3 alone does not set this.
    bool coalesced = false;
};

struct ChainedBind
{
    std::uint64_t location;
    std::uint32_t import_index;
    std::uint8_t inline_addend;
    // Written by a classic lazy-bind stream into a __la_symbol_ptr section of type
    // S_LAZY_SYMBOL_POINTERS that shares no address with another section. Distinguishes
    // repeated binds; this flag does not defer import resolution. Never set for chained fixups.
    bool lazy = false;
};

struct ChainedRebase
{
    std::uint64_t location;
    std::uint64_t target;
    std::uint8_t high8 = 0;
};

struct ChainedFixups
{
    std::vector<ChainedImport> imports;
    std::vector<ChainedBind> binds;
    std::vector<ChainedRebase> rebases;
    // Strong definitions advertised by classic weak-bind symbol markers.
    std::vector<std::string> strong_definition_markers;
};

// Locations and untagged rebase targets are relative to the preferred __TEXT address.
// Generic 64-bit chained rebases carry a separate high byte in the relocated word.
// Positive library ordinals are one-based dependency indexes, excluding LC_ID_DYLIB.
// Ordinals 0, -1, -2 and -3 identify self, main executable, flat and weak lookup.
// Bind entries index imports from zero. The table and inline addends are separate.
[[nodiscard]] std::expected<ChainedFixups, ParseError>
inspect_chained_fixups(const std::vector<std::byte>& bytes);

// Also accepts LC_DYLD_INFO opcodes, normalized into the same records with zero
// inline addends. Lazy binds are reported with the other binds, marked lazy when
// their slot is a lazy symbol pointer; classic weak binds use ordinal -3. A weak
// declaration can have an import without any bind slots.
// A bind replaces an exact rebase of its slot. A slot bound more than once is
// reported once: a repeated bind collapses, and a classic weak bind replaces an
// ordinary bind of the same symbol and addend, whose import stays listed. Other
// overlapping binds, non-pointer fixups and writes outside file-backed writable
// data are rejected.
[[nodiscard]] std::expected<ChainedFixups, ParseError>
inspect_fixups(const std::vector<std::byte>& bytes);

} // namespace logic_compat::macho
