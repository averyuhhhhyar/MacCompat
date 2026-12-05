// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <cstdio>

// The returned Darwin errno slot belongs to the calling host thread.
extern "C" [[nodiscard]] int* logic_compat_darwin_error() noexcept;

// Uses a host descriptor. On failure returns -1 and sets Darwin errno.
extern "C" [[nodiscard]] auto logic_compat_darwin_write(int descriptor, const void* buffer,
                                                        logic_compat::usize length) noexcept
    -> logic_compat::i64;

namespace logic_compat::darwin
{

// Closes a host descriptor once. On failure returns -1 and sets Darwin errno.
[[nodiscard]] int close_descriptor(int descriptor) noexcept;

// An all-ones owner or group leaves that ID unchanged.
[[nodiscard]] int change_descriptor_owner(int descriptor, u32 owner, u32 group) noexcept;

// Streams are opaque guest handles. Close consumes a live handle even on error.
[[nodiscard]] auto open_stream(const char* path, const char* mode) noexcept -> std::FILE*;
[[nodiscard]] auto close_stream(std::FILE* stream) noexcept -> int;
[[nodiscard]] auto stream_descriptor(std::FILE* stream) noexcept -> int;
[[nodiscard]] auto write_stream(const void* data, usize size, usize count,
                                std::FILE* stream) noexcept -> usize;

} // namespace logic_compat::darwin
