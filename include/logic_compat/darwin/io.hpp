// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <cstdio>

// The returned Darwin errno slot belongs to the calling host thread.
extern "C" [[nodiscard]] auto logic_compat_darwin_error() noexcept -> logic_compat::i32*;

// Uses a host descriptor. On failure returns -1 and sets Darwin errno.
extern "C" [[nodiscard]] auto logic_compat_darwin_write(logic_compat::i32 descriptor,
                                                        const void* buffer,
                                                        logic_compat::usize length) noexcept
    -> logic_compat::i64;

namespace logic_compat::darwin
{

// Closes a host descriptor once. On failure returns -1 and sets Darwin errno.
[[nodiscard]] auto close_descriptor(i32 descriptor) noexcept -> i32;

// An all-ones owner or group leaves that ID unchanged.
[[nodiscard]] auto change_descriptor_owner(i32 descriptor, u32 owner, u32 group) noexcept -> i32;

// Streams are opaque guest handles. Close consumes a live handle even on error.
[[nodiscard]] auto open_stream(const char* path, const char* mode) noexcept -> std::FILE*;
[[nodiscard]] auto close_stream(std::FILE* stream) noexcept -> i32;
[[nodiscard]] auto stream_descriptor(std::FILE* stream) noexcept -> i32;
[[nodiscard]] auto write_stream(const void* data, usize size, usize count,
                                std::FILE* stream) noexcept -> usize;

} // namespace logic_compat::darwin
