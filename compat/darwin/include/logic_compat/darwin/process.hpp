// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

// Darwin pid_t is a signed 32-bit value. The prefixed symbol avoids interposing
// on the host's libc getpid.
extern "C" [[nodiscard]] auto logic_compat_darwin_getpid() noexcept -> i32;

extern "C" [[nodiscard]] auto logic_compat_darwin_geteuid() noexcept -> u32;

namespace logic_compat::darwin
{

struct MachTimebaseInfo
{
    u32 numer;
    u32 denom;
};

[[nodiscard]] auto mach_absolute_time() noexcept -> u64;
[[nodiscard]] auto mach_timebase_info(MachTimebaseInfo* info) noexcept -> i32;

} // namespace logic_compat::darwin
