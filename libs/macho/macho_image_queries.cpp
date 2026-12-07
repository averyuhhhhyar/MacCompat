// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_image_queries_internal.hpp"

#include <logic_compat/byte_range.hpp>
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/macho/binding.hpp>

#include <algorithm>
#include <bit>
#include <cstring>
#include <tuple>

namespace logic_compat::macho
{
namespace
{
constexpr u32 vm_read = 1;
constexpr u32 nlist_size = 16;

template <typename T> T read_word(const std::byte* bytes) noexcept
{
    return decode_integer<T>(std::span<const std::byte, sizeof(T)>(bytes, sizeof(T)),
                             std::endian::little);
}

template <typename T> bool reserve_records(std::vector<T>& records, usize count, u64& budget)
{
    if (count > budget / sizeof(T))
    {
        return false;
    }
    records.reserve(count);
    if (records.capacity() > budget / sizeof(T))
    {
        return false;
    }
    budget -= records.capacity() * sizeof(T);
    return true;
}

bool mapped_section(const Segment& segment, const Section& section)
{
    if (segment.initial_protection == 0 || section.segment_name != segment.name ||
        section.address < segment.virtual_address || segment.virtual_size == 0)
    {
        return false;
    }
    const u64 offset = section.address - segment.virtual_address;
    if (!byte_range_fits(segment.virtual_size, offset, section.size))
    {
        return false;
    }
    return !section.has_file_contents || section.size == 0 ||
           (byte_range_fits(segment.file_size, offset, section.size) &&
            section.file_offset == segment.file_offset + offset);
}

auto section_key(const Section* section) noexcept -> std::pair<std::string_view, std::string_view>
{
    return {section->segment_name, section->name};
}

auto symbol_key(const detail::ImageQueries& queries, u32 index) noexcept -> std::pair<u8, u64>
{
    const auto* record = queries.nlist + index * nlist_size;
    return {std::to_integer<u8>(record[5]), read_word<u64>(record + 8)};
}

bool index_symbols(detail::ImageQueries& queries, const detail::ImageSource& source,
                   const MappedImage& mapping, u64& budget)
{
    const auto& table = source.symbols;
    const auto [local, locals, external, externals] = table.groups;
    if ((!locals && !externals) || !byte_range_fits(table.symbol_count, local, locals) ||
        !byte_range_fits(table.symbol_count, external, externals) ||
        (locals && externals && local < external + externals && external < local + locals))
    {
        return true;
    }
    const auto& segments = source.inspection.segments;
    const auto linkedit = std::ranges::find(segments, "__LINKEDIT", &Segment::name);
    if (linkedit == segments.end() || linkedit->initial_protection != vm_read)
    {
        return true;
    }
    const auto mapped_table = [&](u32 file_offset, u64 size) -> const std::byte*
    {
        if (!size || file_offset < linkedit->file_offset ||
            !byte_range_fits(linkedit->file_size, file_offset - linkedit->file_offset, size))
        {
            return nullptr;
        }
        const auto offset = (linkedit->virtual_address - mapping.guest_base()) +
                            (file_offset - linkedit->file_offset);
        const auto* bytes = mapping.host_base() + offset;
        // Return names only from the validated byte sequence, including its terminators.
        return std::memcmp(bytes, source.slice.view().data() + file_offset, size) == 0 ? bytes
                                                                                       : nullptr;
    };
    queries.nlist = mapped_table(table.symbol_offset, u64{table.symbol_count} * nlist_size);
    queries.strings =
        reinterpret_cast<const char*>(mapped_table(table.string_offset, table.string_size));
    if (!queries.nlist || !queries.strings)
    {
        return true;
    }
    if (!reserve_records(queries.symbols, locals + externals, budget))
    {
        return false;
    }
    const auto append = [&](u32 first, u32 count)
    {
        for (u32 index = first; index < first + count; ++index)
        {
            const auto* record = queries.nlist + index * nlist_size;
            const auto [ordinal, value] = symbol_key(queries, index);
            // N_SECT, excluding debug records, regardless of private or external linkage.
            if ((std::to_integer<u8>(record[4]) & 0xee) != 0x0e || ordinal == 0 ||
                ordinal > queries.symbol_sections.size())
            {
                continue;
            }
            const auto* section = queries.symbol_sections[ordinal - 1];
            const u32 name = read_word<u32>(record);
            if (section && value >= section->address && value - section->address < section->size &&
                name < table.string_size && name != 0 && queries.strings[name] != '\0')
            {
                queries.symbols.push_back(index);
            }
        }
    };
    append(external, externals);
    append(local, locals);
    std::ranges::sort(queries.symbols, {},
                      [&](u32 index)
                      {
                          // upper_bound chooses the last equal value: global before local, then
                          // first nlist.
                          return std::tuple{symbol_key(queries, index),
                                            index >= external && index - external < externals,
                                            ~index};
                      });
    return true;
}

void symbolize(const detail::ImageQueries& queries, const MappedImage& mapping, u64 vm_address,
               ImageAddressInfo& result) noexcept
{
    const auto& sections = queries.symbol_sections;
    const auto section =
        std::ranges::find_if(sections,
                             [&](const Section* candidate)
                             {
                                 return candidate && vm_address >= candidate->address &&
                                        vm_address - candidate->address < candidate->size;
                             });
    if (section == sections.end())
    {
        return;
    }
    const auto ordinal = static_cast<u8>(section - sections.begin() + 1);
    const auto found = std::ranges::upper_bound(queries.symbols, std::pair{ordinal, vm_address}, {},
                                                [&](u32 index)
                                                {
                                                    return symbol_key(queries, index);
                                                });
    if (found == queries.symbols.begin())
    {
        return;
    }
    const auto index = *std::prev(found);
    const auto [symbol_section, value] = symbol_key(queries, index);
    if (symbol_section == ordinal)
    {
        const auto* address = mapping.host_base() + (value - mapping.guest_base());
        if (address != result.header)
        {
            const char* name = queries.strings + read_word<u32>(queries.nlist + index * nlist_size);
            result.symbol = name + (*name == '_');
            result.symbol_address = address;
        }
    }
}
} // namespace

auto detail::prepare_image_queries(const ImageSource& source, const MappedImage& mapping,
                                   u64& remaining_metadata)
    -> std::expected<ImageQueries, ParseError>
{
    ImageQueries queries;
    const auto& image = source.inspection;
    const auto& segments = image.segments;
    const auto text = std::ranges::find(segments, "__TEXT", &Segment::name);
    constexpr usize header_size = 32;
    if (text == segments.end() || !(text->initial_protection & vm_read) || text->file_offset != 0 ||
        text->file_size < header_size)
    {
        return queries;
    }
    const auto* header = mapping.host_base() + (text->virtual_address - mapping.guest_base());
    if (read_word<u32>(header + 20) > text->file_size - header_size)
    {
        return queries;
    }
    queries.header = header;
    usize section_count = 0;
    for (const auto& segment : segments)
    {
        section_count += segment.sections.size();
    }
    auto budget = remaining_metadata;
    const auto limit = [&]
    {
        return std::unexpected(ParseError{ErrorCode::dependency_limit, image.slice_offset,
                                          "loaded image queries exceed graph metadata limit"});
    };
    // n_sect is one-based and only eight bits wide. Larger section lists remain name-queryable.
    const auto symbol_sections = std::min<usize>(section_count, 255);
    if (!reserve_records(queries.segments, segments.size(), budget) ||
        !reserve_records(queries.named_sections, section_count, budget) ||
        !reserve_records(queries.symbol_sections, symbol_sections, budget))
    {
        return limit();
    }
    for (const auto& segment : segments)
    {
        if (segment.initial_protection != 0 && segment.virtual_size != 0)
        {
            queries.segments.push_back(&segment);
        }
        for (const auto& section : segment.sections)
        {
            const auto* valid = mapped_section(segment, section) ? &section : nullptr;
            if (valid && (segment.initial_protection & vm_read))
            {
                queries.named_sections.push_back(valid);
            }
            if (queries.symbol_sections.size() < symbol_sections)
            {
                queries.symbol_sections.push_back(valid);
            }
        }
    }
    std::ranges::sort(queries.named_sections, {}, section_key);
    std::ranges::sort(queries.segments, {}, &Segment::virtual_address);
    if (!index_symbols(queries, source, mapping, budget))
    {
        return limit();
    }
    remaining_metadata = budget;
    return queries;
}

const std::byte* BoundGraph::image_header(usize image_index) const noexcept
{
    return image_index < queries_.size() ? queries_[image_index].header : nullptr;
}

auto BoundGraph::section_data(const void* header, std::string_view segment,
                              std::string_view name) const noexcept
    -> std::optional<std::span<std::byte>>
{
    if (!header)
    {
        return std::nullopt;
    }
    const auto image = std::ranges::find(queries_, header, &detail::ImageQueries::header);
    if (image == queries_.end())
    {
        return std::nullopt;
    }
    const auto key = std::pair{segment, name};
    const auto matches = std::ranges::equal_range(image->named_sections, key, {}, section_key);
    if (matches.size() != 1)
    {
        return std::nullopt;
    }
    const auto& mapping = mappings_[image - queries_.begin()];
    const auto& section = **matches.begin();
    return std::span(mapping.host_base() + (section.address - mapping.guest_base()), section.size);
}

auto BoundGraph::address_info(const void* address) const noexcept -> std::optional<ImageAddressInfo>
{
    const auto pc = reinterpret_cast<uptr>(address);
    for (usize index = 0; index < queries_.size(); ++index)
    {
        const auto& queries = queries_[index];
        const auto& mapping = mappings_[index];
        const auto base = reinterpret_cast<uptr>(mapping.host_base());
        if (!queries.header || pc < base || pc - base >= mapping.size())
        {
            continue;
        }
        const u64 vm_address = mapping.guest_base() + (pc - base);
        const auto next =
            std::ranges::upper_bound(queries.segments, vm_address, {}, &Segment::virtual_address);
        if (next == queries.segments.begin())
        {
            return std::nullopt;
        }
        const auto* segment = *std::prev(next);
        if (vm_address - segment->virtual_address >= segment->virtual_size)
        {
            return std::nullopt;
        }
        ImageAddressInfo result{graph_.images[index].path.c_str(), queries.header, nullptr,
                                nullptr};
        if (address == result.header)
        {
            result.symbol = "__dso_handle";
            result.symbol_address = result.header;
        }
        else
        {
            symbolize(queries, mapping, vm_address, result);
        }
        return result;
    }
    return std::nullopt;
}
} // namespace logic_compat::macho
