// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <array>
#include <atomic>
#include <cstdarg>
#include <mutex>

namespace logic_compat::darwin
{

struct StdioBuffer
{
    u8* base{};
    i32 size{};
};

// These fields are shared with Intel code, including inline character I/O.
struct StandardStream
{
    static constexpr i16 line_buffered = 1, unbuffered = 2, readable = 4, writable = 8;
    static constexpr i16 end_of_file = 0x20, failed = 0x40;

    u8* next{};
    i32 read_space{};
    i32 write_space{};
    i16 flags;
    i16 fd;
    StdioBuffer buffer{};
    i32 line_buffer_limit{};
    void* cookie = this;
    i32 (*close_fd)(void*);
    i32 (*read_fd)(void*, char*, i32);
    i64 (*seek_fd)(void*, i64, i32);
    i32 (*write_fd)(void*, const char*, i32);
    StdioBuffer pushback{};
    void* private_extension{};
    i32 saved_read_space{};
    std::array<u8, 3> reserved_before_byte{};
    u8 unbuffered_byte{};
    std::array<u8, 32> reserved_tail{};

    static auto lookup(void* stream) noexcept -> StandardStream*;
    auto mutex() noexcept -> std::recursive_mutex&;
    auto close() noexcept -> i32;
    auto flush() noexcept -> i32;
    auto read(void* data, usize size, std::atomic_bool* prompt_contention = nullptr) noexcept
        -> usize;
    auto write(const void* data, usize size) noexcept -> usize;
    auto put_back(i32 character) noexcept -> i32;
    auto read_line(char** line, usize* capacity) noexcept -> i64;
    auto print(const char* format, std::va_list arguments) noexcept -> i32;
    auto seek(i64 offset, i32 origin) noexcept -> i32;
    auto tell() noexcept -> i64;

  private:
    void prepare_buffer() noexcept;
    void reset_write_space() noexcept;
    auto refill(std::atomic_bool* prompt_contention = nullptr) noexcept -> bool;
    void restore_read_buffer() noexcept;
    auto write_bytes(const u8* data, usize size) noexcept -> usize;
    auto flush_output() noexcept -> i32;
    auto allow(i16 mode) noexcept -> bool;
};

auto flush_standard_streams() noexcept -> i32;

} // namespace logic_compat::darwin
