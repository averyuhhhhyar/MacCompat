// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

// Darwin pid_t is a signed 32-bit value. The prefixed symbol avoids interposing
// on the host's libc getpid.
extern "C" [[nodiscard]] std::int32_t logic_compat_darwin_getpid() noexcept;
