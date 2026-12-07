// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/exports.hpp>
#include <logic_compat/macho/inspection_snapshot.hpp>

#include "macho_exports_internal.hpp"
#include "macho_file_internal.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <span>
#include <utility>

namespace logic_compat::macho
{
namespace
{

using Bytes = std::span<const std::byte>;
constexpr std::size_t max_name_length = 4096;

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

struct Edge
{
    std::string_view label;
    std::size_t child;
};

struct Node
{
    Bytes terminal;
    std::size_t end;
};

// ld64 releases that insert exports in address order (609 and 711 do) write a
// symbol that is a prefix of an earlier one as an empty-label last edge from a
// non-terminal node to that symbol's terminal. No other use of an empty label
// is accepted: dyld takes the first matching edge, so later ones are unreachable.
std::expected<Node, const char*> read_node(Bytes trie, std::size_t offset, std::vector<Edge>& edges)
{
    auto node = trie.subspan(offset);
    const auto terminal_size = take_uleb(node);
    if (!terminal_size || *terminal_size >= node.size())
    {
        return std::unexpected("export terminal or child count exceeds trie");
    }
    const auto terminal = node.first(*terminal_size);
    node = node.subspan(*terminal_size);
    const auto child_count = std::to_integer<unsigned>(node.front());
    node = node.subspan(1);

    edges.clear();
    for (unsigned index = 0; index < child_count; ++index)
    {
        const auto label = take_string(node);
        const auto child = take_uleb(node);
        if (!label || !child || *child == 0 || *child >= trie.size())
        {
            return std::unexpected("invalid export edge label or child offset");
        }
        if (label->empty() && (index + 1 != child_count || !terminal.empty()))
        {
            return std::unexpected("misplaced empty export edge label");
        }
        edges.emplace_back(*label, static_cast<std::size_t>(*child));
    }
    const auto end = trie.size() - node.size();
    if (std::ranges::any_of(edges,
                            [&](const Edge& edge)
                            {
                                return offset <= edge.child && edge.child < end;
                            }))
    {
        return std::unexpected("cyclic or overlapping export nodes");
    }
    return Node{terminal, end};
}

using NodeRange = std::pair<std::size_t, std::size_t>;

std::optional<std::size_t> find_overlap(std::vector<NodeRange>& nodes)
{
    std::ranges::sort(nodes);
    const auto second = std::ranges::adjacent_find(nodes,
                                                   [](const NodeRange& left, const NodeRange& right)
                                                   {
                                                       return right.first < left.second;
                                                   });
    return second == nodes.end() ? std::nullopt : std::optional(std::next(second)->first);
}

// Every step consumes part of the name except an empty edge, which leads from
// a non-terminal node to a terminal one and so cannot repeat. A cyclic trie
// therefore ends the walk within twice the name length; it is reported after.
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
    bool after_empty_label = false;
    std::vector<Edge> edges;
    std::vector<NodeRange> visited;
    const auto malformed = [file_offset](std::size_t node_offset, const char* message)
    {
        return std::unexpected(
            ParseError{ErrorCode::malformed, file_offset + node_offset, message});
    };
    for (;;)
    {
        const auto node = read_node(trie, offset, edges);
        if (!node)
        {
            return malformed(offset, node.error());
        }
        if (after_empty_label && node->terminal.empty())
        {
            return malformed(offset, "misplaced empty export edge label");
        }
        const Edge* next = nullptr;
        for (const auto& edge : edges)
        {
            if (!edge.label.empty() && remaining_name.starts_with(edge.label))
            {
                if (next)
                {
                    return malformed(offset, "ambiguous export edges");
                }
                next = &edge;
            }
        }
        if (node->end - offset > detail::max_export_walk_bytes - walked_bytes)
        {
            return std::unexpected(ParseError{ErrorCode::unsupported_exports, file_offset + offset,
                                              "export lookup exceeds traversal limit"});
        }
        walked_bytes += node->end - offset;
        visited.emplace_back(offset, node->end);

        const auto found = remaining_name.empty() && !node->terminal.empty();
        if (!next && !found && !edges.empty() && edges.back().label.empty())
        {
            next = &edges.back();
        }
        if (found || !next)
        {
            if (const auto overlap = find_overlap(visited))
            {
                return malformed(*overlap, "cyclic or overlapping export nodes");
            }
            if (!found)
            {
                return std::nullopt;
            }
            auto result = decode_terminal(node->terminal, symbol, dependency_count,
                                          file_offset + (node->terminal.data() - trie.data()));
            if (!result)
            {
                return std::unexpected(std::move(result.error()));
            }
            return std::move(*result);
        }
        after_empty_label = next->label.empty();
        offset = next->child;
        remaining_name.remove_prefix(next->label.size());
    }
}

struct PendingNode
{
    std::size_t offset;
    std::size_t parent_name_size;
    std::string_view label;
};

struct ImageTrie
{
    Bytes bytes;
    std::size_t dependency_count;
    std::uint64_t file_offset;
};

auto image_trie(Bytes slice, const Inspection& image) -> std::expected<ImageTrie, ParseError>
{
    if (!image.exports_trie)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_exports, image.slice_offset,
                                          "image has no LC_DYLD_EXPORTS_TRIE"});
    }
    const auto [offset, size] = *image.exports_trie;
    const auto dependencies = std::ranges::count_if(image.dynamic_libraries,
                                                    [](const DynamicLibrary& library)
                                                    {
                                                        return library.kind != "id";
                                                    });
    return ImageTrie{slice.subspan(offset, size), static_cast<std::size_t>(dependencies),
                     image.slice_offset + offset};
}

auto find_trie(const std::vector<std::byte>& bytes) -> std::expected<ImageTrie, ParseError>
{
    auto image = inspect_bytes(bytes);
    if (!image)
    {
        return std::unexpected(std::move(image.error()));
    }
    return image_trie(Bytes(bytes).subspan(image->slice_offset, image->slice_size), *image);
}

bool append_export(std::vector<NamedExport>& exports, NamedExport entry, usize& remaining)
{
    // Conservatively charge both string buffers, even when stored inline.
    const auto names = entry.name.capacity() + 1 + entry.symbol.imported_name.capacity() + 1;
    if (names > remaining)
    {
        return false;
    }
    remaining -= names;
    if (exports.size() == exports.capacity())
    {
        // The old allocation remains live until reserve has moved every record.
        const auto old = exports.capacity();
        const auto available = remaining / sizeof(NamedExport);
        const auto next = std::min(std::max(usize{1}, 2 * old), available);
        if (next <= old)
        {
            return false;
        }
        exports.reserve(next);
        if (exports.capacity() > available)
        {
            return false;
        }
        remaining -= (exports.capacity() - old) * sizeof(NamedExport);
    }
    exports.push_back(std::move(entry));
    return true;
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

// Depth first with each node's edges in label order, which yields ascending
// names. Each trie byte belongs to at most one node, so the work is linear in
// the trie apart from sorting sibling labels and copying names.
std::expected<std::vector<NamedExport>, ParseError>
detail::list_exports_in_trie(Bytes trie, std::size_t dependency_count, std::uint64_t file_offset,
                             usize remaining)
{
    std::vector<NamedExport> exports;
    if (trie.empty())
    {
        return exports;
    }
    const auto fail = [file_offset](ErrorCode code, std::size_t offset, const char* message)
    {
        return std::unexpected(ParseError{code, file_offset + offset, message});
    };
    std::vector<bool> claimed(trie.size());
    const auto claim = [&claimed](std::size_t offset, std::size_t end)
    {
        for (; offset < end && !claimed[offset]; ++offset)
        {
            claimed[offset] = true;
        }
        return offset == end;
    };
    std::string name;
    std::vector<Edge> edges;
    std::vector<Edge> terminal_edges;
    std::vector<PendingNode> pending{{0, 0, {}}};
    while (!pending.empty())
    {
        const auto [offset, parent_name_size, label] = pending.back();
        pending.pop_back();
        if (label.size() > max_name_length - parent_name_size)
        {
            return fail(ErrorCode::unsupported_exports, offset, "export name exceeds length limit");
        }
        name.resize(parent_name_size);
        name += label;
        const auto node = read_node(trie, offset, edges);
        if (!node)
        {
            return fail(ErrorCode::malformed, offset, node.error());
        }
        if (!claim(offset, node->end))
        {
            return fail(ErrorCode::malformed, offset, "cyclic or overlapping export nodes");
        }
        auto terminal = node->terminal;
        if (!edges.empty() && edges.back().label.empty())
        {
            // The empty edge's node carries this name's terminal; its own edges
            // compete with this node's for the rest of a name.
            const auto named_offset = edges.back().child;
            edges.pop_back();
            const auto named = read_node(trie, named_offset, terminal_edges);
            if (!named)
            {
                return fail(ErrorCode::malformed, named_offset, named.error());
            }
            if (named->terminal.empty())
            {
                return fail(ErrorCode::malformed, named_offset,
                            "misplaced empty export edge label");
            }
            if (!claim(named_offset, named->end))
            {
                return fail(ErrorCode::malformed, named_offset,
                            "cyclic or overlapping export nodes");
            }
            terminal = named->terminal;
            edges.insert(edges.end(), terminal_edges.begin(), terminal_edges.end());
        }
        if (!terminal.empty())
        {
            if (name.empty())
            {
                return fail(ErrorCode::malformed, offset, "export with an empty name");
            }
            auto symbol = decode_terminal(terminal, name, dependency_count,
                                          file_offset + (terminal.data() - trie.data()));
            if (!symbol)
            {
                return std::unexpected(std::move(symbol.error()));
            }
            if (!append_export(exports, {name, std::move(*symbol)}, remaining))
            {
                return fail(ErrorCode::unsupported_exports, offset, "exports exceed listing limit");
            }
        }
        std::ranges::sort(edges, std::ranges::greater{}, &Edge::label);
        if (std::ranges::adjacent_find(edges,
                                       [](const Edge& longer, const Edge& shorter)
                                       {
                                           return longer.label.starts_with(shorter.label);
                                       }) != edges.end())
        {
            return fail(ErrorCode::malformed, offset, "ambiguous export edges");
        }
        for (const auto& edge : edges)
        {
            pending.emplace_back(edge.child, name.size(), edge.label);
        }
    }
    return exports;
}

std::expected<std::optional<Export>, ParseError> lookup_export(const std::vector<std::byte>& bytes,
                                                               std::string_view symbol)
{
    const auto trie = find_trie(bytes);
    if (!trie)
    {
        return std::unexpected(trie.error());
    }
    return detail::lookup_export_in_trie(trie->bytes, symbol, trie->dependency_count,
                                         trie->file_offset);
}

std::expected<std::vector<NamedExport>, ParseError>
list_exports(const std::vector<std::byte>& bytes)
{
    const auto trie = find_trie(bytes);
    if (!trie)
    {
        return std::unexpected(trie.error());
    }
    return detail::list_exports_in_trie(trie->bytes, trie->dependency_count, trie->file_offset);
}

auto InspectionSnapshot::exports() const -> std::expected<std::vector<NamedExport>, ParseError>
{
    const auto trie = image_trie(source_->slice.view(), source_->inspection);
    if (!trie)
    {
        return std::unexpected(trie.error());
    }
    return detail::list_exports_in_trie(trie->bytes, trie->dependency_count, trie->file_offset);
}

} // namespace logic_compat::macho
