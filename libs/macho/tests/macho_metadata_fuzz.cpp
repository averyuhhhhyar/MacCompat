// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/exports.hpp>
#include <logic_compat/macho/fixups.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size)
{
    const auto* first = reinterpret_cast<const std::byte*>(data);
    const std::vector<std::byte> bytes(first, first + size);
    static_cast<void>(logic_compat::macho::inspect_chained_fixups(bytes));
    static_cast<void>(logic_compat::macho::inspect_fixups(bytes));
    static_cast<void>(logic_compat::macho::lookup_export(bytes, "_maccompat_strong_data"));
    static_cast<void>(logic_compat::macho::lookup_export(bytes, "_maccompat_inline_bind"));
    static_cast<void>(logic_compat::macho::list_exports(bytes));
    return 0;
}
