// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/process.hpp>

#include <type_traits>
#include <unistd.h>

static_assert(std::is_same_v<pid_t, std::int32_t>);

std::int32_t logic_compat_darwin_getpid() noexcept
{
    return ::getpid();
}
