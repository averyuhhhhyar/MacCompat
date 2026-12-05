// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/exports.hpp>

#include "macho_exports_internal.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <utility>

namespace logic_compat::macho
{
namespace
{

using Bytes = std::span<const std::byte>;
constexpr std::size_t max_name_length = 4096;
constexpr std::size_t max_walk_bytes = 4 * 1024 * 1024;

std::optional<std::uint64_t> take_uleb(Bytes& bytes)
{
    std::uint64_t value = 0;
    for (unsigned shift = 0; shift < 64 && !bytes.empty(); shift += 7)
    {
        const auto byte = std::to_integer<unsigned>(bytes.front());
        bytes = bytes.subspan(1);
        const auto payload = byte & 0x7f;
        if (shift == 63 && payload > 1)
        {
            break;
        }
        value |= std::uint64_t{payload} << shift;
        if ((byte & 0x80) == 0)
        {
            return value;
        }
    }
    return std::nullopt;
}

std::optional<std::string_view> take_string(Bytes& bytes)
{
    const auto prefix = bytes.first(std::min(bytes.size(), max_name_length + 1));
    const auto end = std::ranges::find(prefix, std::byte{0});
    if (end == prefix.end())
    {
        return std::nullopt;
    }
    const auto size = static_cast<std::size_t>(end - prefix.begin());
    const std::string_view result(reinterpret_cast<const char*>(prefix.data()), size);
    bytes = bytes.subspan(size + 1);
    return result;
}

std::expected<Export, ParseError> decode_terminal(Bytes terminal, std::string_view symbol,
                                                  std::size_t dependency_count,
                                                  std::uint64_t file_offset)
{
    const auto malformed = [file_offset](const char* message)
    {
        return std::unexpected(ParseError{ErrorCode::malformed, file_offset, message});
    };
    const auto flags = take_uleb(terminal);
    const auto value = take_uleb(terminal);
    if (!flags || !value)
    {
        return malformed("invalid export terminal flags or value");
    }
    constexpr std::uint64_t kind_mask = 0x03;
    constexpr std::uint64_t weak_definition = 0x04;
    constexpr std::uint64_t reexport = 0x08;
    constexpr std::uint64_t stub_and_resolver = 0x10;
    constexpr auto supported_flags = kind_mask | weak_definition | reexport | stub_and_resolver;
    const auto kind = *flags & kind_mask;
    if ((*flags & ~supported_flags) != 0 || kind == 3)
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_exports, file_offset, "unsupported export flags"});
    }
    Export result{};
    result.weak_definition = (*flags & weak_definition) != 0;
    if ((*flags & reexport) != 0)
    {
        if (kind != 0 || (*flags & stub_and_resolver) != 0 || *value == 0 ||
            *value > dependency_count)
        {
            return malformed("invalid re-export flags or library ordinal");
        }
        const auto imported_name = take_string(terminal);
        if (!imported_name)
        {
            return malformed("invalid re-export name");
        }
        result.kind = ExportKind::reexport;
        result.library_ordinal = static_cast<std::uint32_t>(*value);
        result.imported_name = imported_name->empty() ? symbol : *imported_name;
    }
    else
    {
        constexpr std::array kinds{ExportKind::regular, ExportKind::thread_local_symbol,
                                   ExportKind::absolute};
        result.kind = kinds[kind];
        result.value = *value;
        if ((*flags & stub_and_resolver) != 0)
        {
            result.resolver_offset = take_uleb(terminal);
            if (kind != 0 || !result.resolver_offset)
            {
                return malformed("invalid export resolver");
            }
        }
    }
    if (!terminal.empty())
    {
        return malformed("trailing bytes in export terminal");
    }
    return result;
}

std::expected<std::optional<Export>, ParseError> walk_trie(Bytes trie, std::string_view symbol,
                                                           std::size_t dependency_count,
                                                           std::uint64_t file_offset)
{
    if (trie.empty())
    {
        return std::nullopt;
    }
    std::size_t walked_bytes = 0;
    std::size_t offset = 0;
    auto remaining_name = symbol;
    std::vector<std::pair<std::size_t, std::size_t>> visited;
    for (;;)
    {
        const auto malformed = [file_offset, offset](const char* message)
        {
            return std::unexpected(ParseError{ErrorCode::malformed, file_offset + offset, message});
        };
        auto node = trie.subspan(offset);
        const auto terminal_size = take_uleb(node);
        if (!terminal_size || *terminal_size >= node.size())
        {
            return malformed("export terminal or child count exceeds trie");
        }
        const auto terminal = node.first(*terminal_size);
        node = node.subspan(*terminal_size);
        const auto child_count = std::to_integer<unsigned>(node.front());
        node = node.subspan(1);

        std::optional<std::size_t> next;
        std::size_t match_length = 0;
        std::size_t first_forward_child = trie.size();
        for (unsigned index = 0; index < child_count; ++index)
        {
            const auto label = take_string(node);
            const auto child = take_uleb(node);
            if (!label || label->empty() || !child || *child == 0 || *child >= trie.size())
            {
                return malformed("invalid export edge label or child offset");
            }
            if (*child >= offset)
            {
                first_forward_child =
                    std::min(first_forward_child, static_cast<std::size_t>(*child));
            }
            if (remaining_name.starts_with(*label))
            {
                if (next)
                {
                    return malformed("ambiguous export edges");
                }
                next = *child;
                match_length = label->size();
            }
        }

        const auto node_end = trie.size() - node.size();
        if (first_forward_child < node_end || std::ranges::any_of(
                                                  visited,
                                                  [&](const auto& range)
                                                  {
                                                      return offset < range.second &&
                                                             range.first < node_end;
                                                  }))
        {
            return malformed("cyclic or overlapping export nodes");
        }
        if (node_end - offset > max_walk_bytes - walked_bytes)
        {
            return std::unexpected(ParseError{ErrorCode::unsupported_exports, file_offset + offset,
                                              "export lookup exceeds traversal limit"});
        }
        walked_bytes += node_end - offset;
        if (remaining_name.empty() && !terminal.empty())
        {
            auto result = decode_terminal(terminal, symbol, dependency_count,
                                          file_offset + (terminal.data() - trie.data()));
            if (!result)
            {
                return std::unexpected(std::move(result.error()));
            }
            return std::move(*result);
        }
        if (!next)
        {
            return std::nullopt;
        }
        visited.emplace_back(offset, node_end);
        offset = *next;
        remaining_name.remove_prefix(match_length);
    }
}

} // namespace

std::expected<std::optional<Export>, ParseError>
detail::lookup_export_in_trie(Bytes trie, std::string_view symbol, std::size_t dependency_count,
                              std::uint64_t file_offset)
{
    if (symbol.size() > max_name_length || symbol.find('\0') != std::string_view::npos)
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_exports, file_offset, "invalid export lookup name"});
    }
    if (symbol.empty())
    {
        return std::nullopt;
    }
    return walk_trie(trie, symbol, dependency_count, file_offset);
}

std::expected<std::optional<Export>, ParseError> lookup_export(const std::vector<std::byte>& bytes,
                                                               std::string_view symbol)
{
    auto image = inspect_bytes(bytes);
    if (!image)
    {
        return std::unexpected(std::move(image.error()));
    }
    if (!image->exports_trie)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_exports, image->slice_offset,
                                          "image has no LC_DYLD_EXPORTS_TRIE"});
    }
    const auto [offset, size] = *image->exports_trie;
    const auto file_offset = image->slice_offset + offset;
    const auto dependencies = std::ranges::count_if(image->dynamic_libraries,
                                                    [](const DynamicLibrary& library)
                                                    {
                                                        return library.kind != "id";
                                                    });
    return detail::lookup_export_in_trie(Bytes(bytes).subspan(file_offset, size), symbol,
                                         dependencies, file_offset);
}

} // namespace logic_compat::macho
