// SPDX-License-Identifier: GPL-3.0-or-later
#include "../intel_tlv_storage.hpp"

#include <logic_compat/macho/binding.hpp>
#include <logic_compat/macho/thread_exit.hpp>

#include <array>
#include <cstdlib>

extern "C" unsigned next_non_tls_use()
{
    static unsigned uses = 0;
    // An empty entry is rejected before filesystem access or guest TLV setup.
    const auto graph = logic_compat::macho::bind_graph({}, "/");
    return !graph && graph.error().code == logic_compat::macho::ErrorCode::unsupported_dependency
               ? ++uses
               : 0;
}

extern "C" bool access_scoped_tlv()
{
    logic_compat::macho::ThreadExitObserver observer(
        []() noexcept
        {
            std::abort();
        });
    constexpr std::array source{std::byte{41}};
    logic_compat::macho::detail::IntelTlvStorage storage(source, 1);
    return observer.arm_current_thread() &&
           *static_cast<std::byte*>(storage.address(0)) == source.front();
}
