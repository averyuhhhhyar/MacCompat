// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/process.hpp>

#include <type_traits>
#include <unistd.h>

static_assert(std::is_same_v<pid_t, i32>);
static_assert(std::is_same_v<uid_t, u32>);

auto logic_compat_darwin_getpid() noexcept -> i32
{
    return ::getpid();
}

auto logic_compat_darwin_geteuid() noexcept -> u32
{
    return ::geteuid();
}
