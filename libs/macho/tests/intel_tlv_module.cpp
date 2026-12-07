// SPDX-License-Identifier: GPL-3.0-or-later
#include "../intel_tlv_storage.hpp"

#include <logic_compat/macho/compact_unwind.hpp>

#include <array>

extern "C" unsigned next_non_tls_use()
{
    static unsigned uses = 0;
    // Exercise the linked Mach-O library without creating per-thread storage.
    const auto record = logic_compat::macho::find_compact_unwind_record({}, 0);
    return record && !*record ? ++uses : 0;
}

extern "C" bool access_scoped_tlv()
{
    constexpr std::array source{std::byte{41}};
    logic_compat::macho::detail::IntelTlvStorage storage(source, 1);
    return *static_cast<std::byte*>(storage.address(0)) == source.front();
}
