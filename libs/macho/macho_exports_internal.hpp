// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/exports.hpp>

#include <span>

namespace logic_compat::macho::detail
{

std::expected<std::optional<Export>, ParseError>
lookup_export_in_trie(std::span<const std::byte> trie, std::string_view symbol,
                      std::size_t dependency_count, std::uint64_t file_offset);

std::expected<std::vector<NamedExport>, ParseError>
list_exports_in_trie(std::span<const std::byte> trie, std::size_t dependency_count,
                     std::uint64_t file_offset);

} // namespace logic_compat::macho::detail
