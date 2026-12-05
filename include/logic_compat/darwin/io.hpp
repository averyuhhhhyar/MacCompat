// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

// The returned Darwin errno slot belongs to the calling host thread.
extern "C" [[nodiscard]] int* logic_compat_darwin_error() noexcept;

// Uses a host descriptor. On failure returns -1 and sets Darwin errno.
extern "C" [[nodiscard]] std::int64_t logic_compat_darwin_write(int descriptor, const void* buffer,
                                                                std::size_t length) noexcept;

namespace logic_compat::darwin
{

// Closes a host descriptor once. On failure returns -1 and sets Darwin errno.
[[nodiscard]] int close_descriptor(int descriptor) noexcept;

// An all-ones owner or group leaves that ID unchanged.
[[nodiscard]] int change_descriptor_owner(int descriptor, std::uint32_t owner,
                                          std::uint32_t group) noexcept;

} // namespace logic_compat::darwin
