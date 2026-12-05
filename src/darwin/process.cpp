// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/process.hpp>

#include <cstdlib>
#include <ctime>
#include <type_traits>
#include <unistd.h>

static_assert(std::is_same_v<pid_t, i32>);
static_assert(std::is_same_v<uid_t, u32>);
static_assert(sizeof(LogicCompatMachTimebaseInfo) == 8 &&
              alignof(LogicCompatMachTimebaseInfo) == 4);
static_assert(offsetof(LogicCompatMachTimebaseInfo, denom) == 4);

auto logic_compat_darwin_getpid() noexcept -> i32
{
    return ::getpid();
}

auto logic_compat_darwin_geteuid() noexcept -> u32
{
    return ::geteuid();
}

auto logic_compat_darwin_mach_absolute_time() noexcept -> u64
{
    constexpr u64 nanoseconds_per_second = 1'000'000'000;
    timespec now{};
    if (::clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    {
        // There is no error result; a fabricated reading could move the clock backwards.
        std::abort();
    }
    return static_cast<u64>(now.tv_sec) * nanoseconds_per_second + static_cast<u64>(now.tv_nsec);
}

auto logic_compat_darwin_mach_timebase_info(LogicCompatMachTimebaseInfo* info) noexcept -> i32
{
    constexpr i32 kern_invalid_argument = 4;
    if (!info)
    {
        return kern_invalid_argument;
    }
    // The Linux clock already yields nanoseconds.
    *info = {1, 1};
    return 0;
}
