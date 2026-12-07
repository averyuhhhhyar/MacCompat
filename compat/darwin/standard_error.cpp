// SPDX-License-Identifier: GPL-3.0-or-later
#include "io_internal.hpp"

#include <logic_compat/darwin/io.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <mutex>

#include <unistd.h>

namespace logic_compat::darwin
{
namespace
{

constexpr i16 unbuffered = 0x2;
constexpr i16 writable = 0x8;
constexpr i16 end_of_file = 0x20;
constexpr i16 stream_failed = 0x40;

struct StdioBuffer
{
    u8* base{};
    i32 size{};
};

struct StderrFile
{
    u8* next{};
    i32 read_space{};
    i32 write_space{};
    i16 flags = writable | unbuffered;
    i16 fd = STDERR_FILENO;
    StdioBuffer buffer{};
    i32 line_buffer_limit{};
    void* cookie = this;
    i32 (*close_fd)(void*);
    i32 (*read_fd)(void*, char*, i32);
    i64 (*seek_fd)(void*, i64, i32);
    i32 (*write_fd)(void*, const char*, i32);
    // Pushback, private stdio extension and line-reader storage are unused.
    std::array<u8, 31> reserved_before_byte{};
    u8 unbuffered_byte{};
    std::array<u8, 32> reserved_tail{};
};

static_assert(sizeof(StderrFile) == 152 && alignof(StderrFile) == 8);
static_assert(offsetof(StderrFile, read_space) == 8 && offsetof(StderrFile, write_space) == 12);
static_assert(offsetof(StderrFile, flags) == 16 && offsetof(StderrFile, fd) == 18);
static_assert(offsetof(StderrFile, buffer) == 24 && offsetof(StderrFile, line_buffer_limit) == 40);
static_assert(offsetof(StderrFile, cookie) == 48 && offsetof(StderrFile, write_fd) == 80);
static_assert(offsetof(StderrFile, close_fd) == 56 && offsetof(StderrFile, read_fd) == 64 &&
              offsetof(StderrFile, seek_fd) == 72);
static_assert(offsetof(StderrFile, unbuffered_byte) == 119);

auto cookie_fd(void* cookie) noexcept -> i32
{
    return static_cast<StderrFile*>(cookie)->fd;
}

auto close_fd(void* cookie) noexcept -> i32
{
    return close_descriptor(cookie_fd(cookie));
}

auto read_fd(void* cookie, char* data, i32 count) noexcept -> i32
{
    if (count < 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return -1;
    }
    const auto saved_errno = errno;
    const auto result = ::read(cookie_fd(cookie), data, static_cast<usize>(count));
    finish_io_call(saved_errno, result == -1);
    return static_cast<i32>(result);
}

auto seek_fd(void* cookie, i64 offset, i32 origin) noexcept -> i64
{
    const auto saved_errno = errno;
    const auto result = ::lseek(cookie_fd(cookie), offset, origin);
    finish_io_call(saved_errno, result == -1);
    return result;
}

auto write_fd(void* cookie, const char* data, i32 count) noexcept -> i32
{
    if (count < 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return -1;
    }
    return static_cast<i32>(
        logic_compat_darwin_write(cookie_fd(cookie), data, static_cast<usize>(count)));
}

constinit StderrFile file{
    .close_fd = close_fd, .read_fd = read_fd, .seek_fd = seek_fd, .write_fd = write_fd};
std::mutex file_mutex;

} // namespace

constinit void* standard_error_pointer = &file;

auto standard_error::owns(const void* stream) noexcept -> bool
{
    // The guest can reassign __stderrp. Previously saved FILE pointers still identify this stream.
    return stream == &file;
}

auto standard_error::descriptor() noexcept -> i32
{
    const std::scoped_lock lock(file_mutex);
    return file.fd;
}

auto standard_error::close() noexcept -> i32
{
    const std::scoped_lock lock(file_mutex);
    const auto result = close_fd(&file);
    file.flags = 0;
    file.fd = -1;
    file.read_space = file.write_space = 0;
    file.next = nullptr;
    file.buffer = {};
    return result;
}

void standard_error::reject_read() noexcept
{
    const std::scoped_lock lock(file_mutex);
    file.flags |= stream_failed;
    *logic_compat_darwin_error() = darwin_ebadf;
}

auto standard_error::write(const void* buffer, usize bytes) noexcept -> usize
{
    const std::scoped_lock lock(file_mutex);
    file.buffer = {&file.unbuffered_byte, 1};
    file.next = file.buffer.base;
    file.write_space = 0;
    const auto* data = static_cast<const char*>(buffer);
    usize written = 0;
    while (written < bytes)
    {
        const auto size = std::min<usize>(bytes - written, std::numeric_limits<i32>::max());
        const auto result = write_fd(&file, data + written, static_cast<i32>(size));
        if (result <= 0)
        {
            if (result == 0)
            {
                *logic_compat_darwin_error() = darwin_eio;
            }
            file.flags |= stream_failed;
            break;
        }
        written += static_cast<usize>(result);
    }
    return written;
}

auto standard_error::print(const char* format, std::va_list arguments) noexcept -> i32
{
    const std::scoped_lock lock(file_mutex);
    if (file.fd < 0)
    {
        file.flags |= stream_failed;
        *logic_compat_darwin_error() = darwin_ebadf;
        return -1;
    }
    file.buffer = {&file.unbuffered_byte, 1};
    file.next = file.buffer.base;
    file.write_space = 0;
    const auto saved_errno = errno;
    const auto result = ::vdprintf(file.fd, format, arguments);
    finish_io_call(saved_errno, result < 0);
    if (result < 0)
    {
        file.flags |= stream_failed;
    }
    return result;
}

auto standard_error::seek(i64 offset, i32 origin) noexcept -> i32
{
    const std::scoped_lock lock(file_mutex);
    if (seek_fd(&file, offset, origin) == -1)
    {
        return -1;
    }
    file.flags &= ~end_of_file;
    return 0;
}

auto standard_error::tell() noexcept -> i64
{
    const std::scoped_lock lock(file_mutex);
    return seek_fd(&file, 0, SEEK_CUR);
}

void standard_error::rewind() noexcept
{
    const std::scoped_lock lock(file_mutex);
    (void)seek_fd(&file, 0, SEEK_SET);
    file.flags &= ~(end_of_file | stream_failed);
}

auto standard_error::error_indicator() noexcept -> i32
{
    const std::scoped_lock lock(file_mutex);
    return (file.flags & stream_failed) != 0;
}

void standard_error::clear_indicators() noexcept
{
    const std::scoped_lock lock(file_mutex);
    file.flags &= ~(end_of_file | stream_failed);
}

} // namespace logic_compat::darwin
