// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <cstdarg>

namespace logic_compat::darwin
{

inline constexpr i32 darwin_eio = 5;
inline constexpr i32 darwin_ebadf = 9;
inline constexpr i32 darwin_einval = 22;
void finish_io_call(i32 saved_errno, bool failed) noexcept;

namespace standard_error
{
auto owns(const void* stream) noexcept -> bool;
auto descriptor() noexcept -> i32;
auto close() noexcept -> i32;
void reject_read() noexcept;
auto write(const void* buffer, usize bytes) noexcept -> usize;
auto print(const char* format, std::va_list arguments) noexcept -> i32;
auto seek(i64 offset, i32 origin) noexcept -> i32;
auto tell() noexcept -> i64;
void rewind() noexcept;
auto error_indicator() noexcept -> i32;
void clear_indicators() noexcept;
} // namespace standard_error
} // namespace logic_compat::darwin
