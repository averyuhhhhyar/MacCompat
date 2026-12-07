// SPDX-License-Identifier: GPL-3.0-or-later
#include "../intel_tlv_storage.hpp"

#include <array>

extern "C" bool access_scoped_tlv()
{
    constexpr std::array source{std::byte{41}};
    logic_compat::macho::detail::IntelTlvStorage storage(source, 1);
    return *static_cast<std::byte*>(storage.address(0)) == source.front();
}
