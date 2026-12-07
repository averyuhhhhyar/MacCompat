// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

#include <string_view>

namespace logic_compat::macho
{

enum class ExportKind
{
    regular,
    thread_local_symbol,
    absolute,
    reexport
};

struct Export
{
    ExportKind kind;
    bool weak_definition;
    // Absolute for ExportKind::absolute, image-relative otherwise. Re-exports have no value.
    std::uint64_t value = 0;
    std::optional<std::uint64_t> resolver_offset;
    std::uint32_t library_ordinal = 0;
    std::string imported_name;
};

struct NamedExport
{
    std::string name;
    Export symbol;
};

// Looks up an exact Mach-O symbol spelling in LC_DYLD_EXPORTS_TRIE. An empty
// result means the symbol is absent. Validates visited nodes, not the entire trie.
// Does not follow re-exports, validate target addresses or invoke resolvers.
[[nodiscard]] std::expected<std::optional<Export>, ParseError>
lookup_export(const std::vector<std::byte>& bytes, std::string_view symbol);

// Lists every export in ascending byte order of its name after validating the
// whole trie. A 64 MiB budget covers retained names and record capacity,
// including both allocations during vector growth. Before admission, one
// candidate may also own its export and re-export names (up to 4096 bytes
// of text each). Unless a walk exceeds its traversal limit, lookup_export
// finds every listed name and no other. Listed names are unique.
[[nodiscard]] std::expected<std::vector<NamedExport>, ParseError>
list_exports(const std::vector<std::byte>& bytes);

} // namespace logic_compat::macho
