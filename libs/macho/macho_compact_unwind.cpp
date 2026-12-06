// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/byte_range.hpp>
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/macho/compact_unwind.hpp>

#include <algorithm>

namespace logic_compat::macho
{
namespace
{
using Bytes = std::span<const std::byte>;
using Lookup = std::expected<std::optional<CompactUnwindRecord>, ParseError>;

template <class Integer = u32> Integer field(Bytes bytes, usize offset)
{
    return decode_integer<Integer>(bytes.subspan(offset).first<sizeof(Integer)>(),
                                   std::endian::little);
}

auto malformed(usize offset, const char* message)
{
    return std::unexpected(ParseError{ErrorCode::malformed, offset, message});
}

struct Range
{
    usize offset;
    usize size;

    bool overlaps(Range other) const
    {
        return size && other.size && offset < other.offset + other.size &&
               other.offset < offset + size;
    }
};

auto decode_page(Bytes section, Range page_range, Range common, u32 first, u32 end, u64 pc)
    -> std::expected<CompactUnwindRecord, ParseError>
{
    const auto page = section.subspan(page_range.offset, page_range.size);
    if (page.size() < 8)
    {
        return malformed(page_range.offset, "truncated compact unwind page");
    }
    const auto kind = field(page, 0);
    const bool compressed = kind == 3;
    if (kind != 2 && !compressed)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_unwind, page_range.offset,
                                          "unsupported compact unwind page kind"});
    }
    const usize header_size = compressed ? 12 : 8;
    const usize stride = compressed ? 4 : 8;
    const usize count = field<u16>(page, 6);
    const Range entries{field<u16>(page, 4), count * stride};
    if (!count || entries.offset < header_size ||
        !byte_range_fits(page.size(), entries.offset, entries.size))
    {
        return malformed(page_range.offset + 4, "invalid compact unwind page entries");
    }
    Range local{};
    if (compressed)
    {
        local = {field<u16>(page, 8), usize{field<u16>(page, 10)} * 4};
        if ((local.size && local.offset < header_size) ||
            !byte_range_fits(page.size(), local.offset, local.size) || entries.overlaps(local))
        {
            return malformed(page_range.offset + 8, "invalid compact unwind local encodings");
        }
    }

    CompactUnwindRecord record{first, end, 0};
    u64 previous = 0;
    for (usize i = 0; i < count; ++i)
    {
        const auto offset = entries.offset + i * stride;
        const auto entry = field(page, offset);
        const u64 start = compressed ? u64{first} + (entry & 0xffffffU) : entry;
        if ((i == 0 && start != first) || (i && start <= previous) || start >= end)
        {
            return malformed(page_range.offset + offset, "invalid compact unwind record ordering");
        }
        u32 encoding;
        if (compressed)
        {
            const usize index = entry >> 24;
            const auto common_count = common.size / 4;
            if (index < common_count)
            {
                encoding = field(section, common.offset + 4 * index);
            }
            else if (index - common_count < local.size / 4)
            {
                encoding = field(page, local.offset + 4 * (index - common_count));
            }
            else
            {
                return malformed(page_range.offset + offset,
                                 "invalid compact unwind encoding index");
            }
        }
        else
        {
            encoding = field(page, offset + 4);
        }
        if (start <= pc)
        {
            record.start_offset = static_cast<u32>(start);
            record.encoding = encoding;
        }
        else if (previous <= pc)
        {
            record.end_offset = static_cast<u32>(start);
        }
        previous = start;
    }
    return record;
}

Lookup resolve_references(Bytes section, Range personalities, Range descriptors,
                          CompactUnwindRecord record)
{
    const usize personality = (record.encoding >> 28) & 3;
    if (personality > personalities.size / 4)
    {
        return malformed(personalities.offset, "invalid compact unwind personality index");
    }
    if (personality)
    {
        record.personality_slot_offset =
            field(section, personalities.offset + 4 * (personality - 1));
    }
    if ((record.encoding & 0x40000000U) != 0)
    {
        for (usize pos = descriptors.offset; pos < descriptors.offset + descriptors.size; pos += 8)
        {
            if (field(section, pos) == record.start_offset)
            {
                if (record.lsda_offset)
                {
                    return malformed(pos, "duplicate compact unwind LSDA descriptor");
                }
                record.lsda_offset = field(section, pos + 4);
            }
        }
        if (!record.lsda_offset)
        {
            return malformed(descriptors.offset, "missing compact unwind LSDA descriptor");
        }
    }
    return record;
}
} // namespace

auto find_compact_unwind_record(Bytes section, u64 pc_offset) -> Lookup
{
    if (section.empty())
    {
        return std::nullopt;
    }
    constexpr usize header_size = 28;
    if (section.size() < header_size)
    {
        return malformed(0, "truncated compact unwind header");
    }
    if (field(section, 0) != 1)
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_unwind, 0, "unsupported compact unwind version"});
    }
    const auto table = [&](usize offset, usize stride) -> Range
    {
        return {field(section, offset), stride * field(section, offset + 4)};
    };
    const auto common = table(4, 4);
    const auto personalities = table(12, 4);
    const auto index = table(20, 12);
    for (const auto range : {common, personalities, index})
    {
        if (!byte_range_fits(section.size(), range.offset, range.size) ||
            (range.size && range.offset < header_size))
        {
            return malformed(range.offset, "invalid compact unwind table extent");
        }
    }
    if (index.size < 12 || common.overlaps(personalities) || index.overlaps(common) ||
        index.overlaps(personalities))
    {
        return malformed(20, "invalid compact unwind table layout");
    }
    const usize sentinel = index.offset + index.size - 12;
    if (field(section, sentinel + 4) != 0)
    {
        return malformed(sentinel + 4, "missing compact unwind index sentinel");
    }
    std::optional<usize> selected;
    for (usize row = index.offset; row < sentinel; row += 12)
    {
        const auto first = field(section, row);
        const auto end = field(section, row + 12);
        if (first >= end)
        {
            return malformed(row, "invalid compact unwind index ordering");
        }
        const usize lsda = field(section, row + 8);
        const usize next_lsda = field(section, row + 20);
        if (next_lsda < lsda || (next_lsda - lsda) % 8 != 0 || next_lsda > section.size())
        {
            return malformed(row + 8, "invalid compact unwind LSDA range");
        }
        if (first <= pc_offset && pc_offset < end)
        {
            selected = row;
        }
    }
    if (!selected)
    {
        return std::nullopt;
    }

    const usize start = field(section, *selected + 4);
    if (start < header_size || start >= section.size())
    {
        return malformed(*selected + 4, "invalid compact unwind page offset");
    }
    Range page{start, std::min<usize>(4096, section.size() - start)};
    const usize lsda_begin = field(section, index.offset + 8);
    const usize lsda_end = field(section, sentinel + 8);
    const Range descriptors{lsda_begin, lsda_end - lsda_begin};
    if (descriptors.size && (lsda_begin < header_size || descriptors.overlaps(index) ||
                             descriptors.overlaps(common) || descriptors.overlaps(personalities)))
    {
        return malformed(index.offset + 8, "invalid compact unwind LSDA extent");
    }
    for (const auto range : {common, personalities, index, descriptors})
    {
        if (page.overlaps(range))
        {
            if (range.offset <= start)
            {
                return malformed(*selected + 4, "compact unwind page overlaps section tables");
            }
            page.size = range.offset - start;
        }
    }
    for (usize row = index.offset; row < sentinel; row += 12)
    {
        const usize other = field(section, row + 4);
        if (row != *selected && other == start)
        {
            return malformed(row + 4, "duplicate compact unwind page");
        }
        if (other > start)
        {
            page.size = std::min(page.size, other - start);
        }
    }
    const auto record = decode_page(section, page, common, field(section, *selected),
                                    field(section, *selected + 12), pc_offset);
    if (!record)
    {
        return std::unexpected(record.error());
    }
    const usize begin = field(section, *selected + 8);
    return resolve_references(section, personalities,
                              {begin, field(section, *selected + 20) - begin}, *record);
}
} // namespace logic_compat::macho
