// SPDX-License-Identifier: GPL-3.0-or-later
#include "../darwin/exception_table.hpp"

extern "C" int LLVMFuzzerTestOneInput(const u8* data, usize size)
{
    const auto bytes = std::as_bytes(std::span(data, size));
    const auto used = logic_compat::objc::darwin::detail::catchall_table_size(bytes, 4096);
    if (used > size || (used && logic_compat::objc::darwin::detail::catchall_table_size(
                                    bytes.first(used), 4096) != used))
    {
        __builtin_trap();
    }
    return 0;
}
