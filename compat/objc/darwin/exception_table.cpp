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
} // namespace

// Validate every path the native personality can read before giving it an owned
// LSDA. A zero type entry is a catch-all and remains zero when copied.
usize catchall_table_size(Bytes bytes, u32 code_size)
{
    if (bytes.size() < 4 || bytes[0] != std::byte{0xff})
    {
        return 0;
    }
    const bool typed = bytes[1] == std::byte{0x9b};
    if (!typed && bytes[1] != std::byte{0xff})
    {
        return 0;
    }
    usize pos = 2;
    u32 length = 0;
    usize types_end = 0;
    if (typed)
    {
        if (!uleb(bytes, pos, length) || !byte_range_fits(bytes.size(), pos, length) || length < 4)
        {
            return 0;
        }
        types_end = pos + length;
    }
    if (pos >= bytes.size() || bytes[pos++] != std::byte{1} || !uleb(bytes, pos, length) ||
        !byte_range_fits(bytes.size(), pos, length))
    {
        return 0;
    }
    const usize actions = pos + length;
    if (typed && types_end - 4 < actions)
    {
        return 0;
    }
    const auto calls = bytes.first(actions);
    u32 previous_end = 0;
    while (pos < actions)
    {
        u32 start, size, pad, action;
        if (!uleb(calls, pos, start) || !uleb(calls, pos, size) || !uleb(calls, pos, pad) ||
            !uleb(calls, pos, action) || start < previous_end ||
            !byte_range_fits(code_size, start, size) || pad >= code_size)
        {
            return 0;
        }
        previous_end = start + size;
        if (action)
        {
            const usize entry = actions + action - 1;
            if (!typed || !pad || !byte_range_fits(types_end - 4, entry, 2) ||
                bytes[entry] != std::byte{1} || bytes[entry + 1] != std::byte{0} ||
                decode_integer<u32>(bytes.subspan(types_end - 4).first<4>(), std::endian::little) !=
                    0)
            {
                return 0;
            }
        }
    }
    return typed ? types_end : actions;
}
} // namespace logic_compat::objc::darwin::detail
