// SPDX-License-Identifier: GPL-3.0-or-later
#include "exception_table.hpp"

#include <logic_compat/byte_range.hpp>
#include <logic_compat/decode_integer.hpp>

namespace logic_compat::objc::darwin::detail
{
namespace
{
using Bytes = std::span<const std::byte>;

bool uleb(Bytes bytes, usize& pos, u32& value)
{
    value = 0;
    for (unsigned shift = 0; shift <= 28 && pos < bytes.size(); shift += 7)
    {
        const auto byte = std::to_integer<u32>(bytes[pos++]);
        if (shift == 28 && byte > 15)
        {
            return false;
        }
        value |= (byte & 127) << shift;
        if (byte < 128)
        {
            return true;
        }
    }
    return false;
}

bool fixed32(Bytes bytes, usize& pos, u32& value)
{
    if (!byte_range_fits(bytes.size(), pos, sizeof(u32)))
    {
        return false;
    }
    value = decode_integer<u32>(bytes.subspan(pos).first<4>(), std::endian::little);
    pos += sizeof(u32);
    return true;
}

bool supported_action(Bytes records, usize offset, bool allow_cleanup_chain)
{
    if (!byte_range_fits(records.size(), offset, 2) || records[offset] != std::byte{1})
    {
        return false;
    }
    // A terminal type-1 handler, optionally followed by Clang's preceding
    // terminal cleanup record (SLEB -3 from the displacement byte).
    return records[offset + 1] == std::byte{0} ||
           (allow_cleanup_chain && records[offset + 1] == std::byte{0x7d} && offset >= 2 &&
            records[offset - 2] == std::byte{0} && records[offset - 1] == std::byte{0});
}

SingleTypeTable read_table(Bytes bytes, u32 code_size, bool allow_nonnull)
{
    if (bytes.size() < 4 || bytes[0] != std::byte{0xff})
    {
        return {};
    }
    const bool typed = bytes[1] == std::byte{0x9b};
    if (!typed && bytes[1] != std::byte{0xff})
    {
        return {};
    }
    usize pos = 2;
    u32 length = 0;
    usize types_end = 0;
    i32 displacement = 0;
    if (typed)
    {
        if (!uleb(bytes, pos, length) || !byte_range_fits(bytes.size(), pos, length) || length < 4)
        {
            return {};
        }
        types_end = pos + length;
        displacement = std::bit_cast<i32>(
            decode_integer<u32>(bytes.first(types_end).last<4>(), std::endian::little));
    }
    if (pos >= bytes.size())
    {
        return {};
    }
    const auto encoding = bytes[pos++];
    const bool typed_handler = allow_nonnull && displacement != 0;
    if ((encoding != std::byte{1} && !(typed_handler && encoding == std::byte{3})) ||
        !uleb(bytes, pos, length) || !byte_range_fits(bytes.size(), pos, length))
    {
        return {};
    }
    const usize actions = pos + length;
    if (typed && types_end - 4 < actions)
    {
        return {};
    }
    const auto calls = bytes.first(actions);
    const auto field = encoding == std::byte{1} ? uleb : fixed32;
    u32 previous_end = 0;
    bool has_handler = false;
    while (pos < actions)
    {
        u32 start, size, pad, action;
        if (!field(calls, pos, start) || !field(calls, pos, size) || !field(calls, pos, pad) ||
            !uleb(calls, pos, action) || start < previous_end ||
            !byte_range_fits(code_size, start, size) || pad >= code_size)
        {
            return {};
        }
        previous_end = start + size;
        if (action)
        {
            if (!typed || !pad || (displacement && !allow_nonnull) ||
                !supported_action(bytes.subspan(actions, types_end - 4 - actions), action - 1,
                                  typed_handler))
            {
                return {};
            }
            has_handler = true;
        }
    }
    return {typed ? types_end : actions, has_handler ? displacement : 0};
}
} // namespace

SingleTypeTable single_type_table(Bytes bytes, u32 code_size)
{
    return read_table(bytes, code_size, true);
}

usize catchall_table_size(Bytes bytes, u32 code_size)
{
    return read_table(bytes, code_size, false).size;
}
} // namespace logic_compat::objc::darwin::detail
