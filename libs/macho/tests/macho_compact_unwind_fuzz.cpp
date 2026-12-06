// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/macho/compact_unwind.hpp>

extern "C" int LLVMFuzzerTestOneInput(const u8* data, usize size)
{
    const auto input = std::as_bytes(std::span(data, size));
    if (size >= sizeof(u32))
    {
        const auto pc = logic_compat::decode_integer<u32>(input.first<4>(), std::endian::little);
        const auto result = logic_compat::macho::find_compact_unwind_record(input.subspan(4), pc);
        if (result && *result && ((*result)->start_offset > pc || pc >= (*result)->end_offset))
        {
            __builtin_trap();
        }
    }
    return 0;
}
