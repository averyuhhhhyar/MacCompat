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
};

struct ChainedBind
{
    std::uint64_t location;
    std::uint32_t import_index;
    std::uint8_t inline_addend;
};

struct ChainedRebase
{
    std::uint64_t location;
    std::uint64_t target;
};

struct ChainedFixups
{
    std::vector<ChainedImport> imports;
    std::vector<ChainedBind> binds;
    std::vector<ChainedRebase> rebases;
};

// Locations and rebase targets are relative to the preferred __TEXT address.
// Positive library ordinals are one-based dependency indexes, excluding LC_ID_DYLIB.
// Ordinals 0, -1, -2 and -3 identify self, main executable, flat and weak lookup.
// Bind entries index imports from zero. The table and inline addends are separate.
[[nodiscard]] std::expected<ChainedFixups, ParseError>
inspect_chained_fixups(const std::vector<std::byte>& bytes);

} // namespace logic_compat::macho
