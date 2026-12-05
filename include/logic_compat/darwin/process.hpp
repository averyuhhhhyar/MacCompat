// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

// Darwin pid_t is a signed 32-bit value. The prefixed symbol avoids interposing
// on the host's libc getpid.
extern "C" [[nodiscard]] auto logic_compat_darwin_getpid() noexcept -> i32;

extern "C" [[nodiscard]] auto logic_compat_darwin_geteuid() noexcept -> u32;

struct LogicCompatMachTimebaseInfo
{
    u32 numer;
    u32 denom;
};

extern "C" [[nodiscard]] auto logic_compat_darwin_mach_absolute_time() noexcept -> u64;
extern "C" [[nodiscard]] auto
logic_compat_darwin_mach_timebase_info(LogicCompatMachTimebaseInfo* info) noexcept -> i32;
