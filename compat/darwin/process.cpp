// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/process.hpp>

#include <cstdlib>
#include <ctime>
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

namespace logic_compat::darwin
{

static_assert(sizeof(MachTimebaseInfo) == 8 && alignof(MachTimebaseInfo) == 4);
static_assert(offsetof(MachTimebaseInfo, denom) == 4);

auto mach_absolute_time() noexcept -> u64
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

auto mach_timebase_info(MachTimebaseInfo* info) noexcept -> i32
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

} // namespace logic_compat::darwin
