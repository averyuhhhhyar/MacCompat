// SPDX-License-Identifier: GPL-3.0-or-later
#include "standard_stream.hpp"
#include "io_internal.hpp"

#include <logic_compat/darwin/io.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>

#include <unistd.h>

namespace logic_compat::darwin
{
namespace
{

static_assert(sizeof(StandardStream) == 152 && alignof(StandardStream) == 8);
static_assert(offsetof(StandardStream, read_space) == 8 &&
              offsetof(StandardStream, write_space) == 12);
static_assert(offsetof(StandardStream, flags) == 16 && offsetof(StandardStream, fd) == 18);
static_assert(offsetof(StandardStream, buffer) == 24 &&
              offsetof(StandardStream, line_buffer_limit) == 40);
static_assert(offsetof(StandardStream, cookie) == 48 && offsetof(StandardStream, write_fd) == 80);
static_assert(offsetof(StandardStream, close_fd) == 56 && offsetof(StandardStream, read_fd) == 64 &&
              offsetof(StandardStream, seek_fd) == 72);
static_assert(offsetof(StandardStream, unbuffered_byte) == 119);
static_assert(offsetof(StandardStream, pushback) == 88 &&
              offsetof(StandardStream, saved_read_space) == 112);

auto cookie_fd(void* cookie) noexcept -> i32
{
    return static_cast<StandardStream*>(cookie)->fd;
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

constinit StandardStream files[]{{.flags = StandardStream::readable,
                                  .fd = STDIN_FILENO,
                                  .close_fd = close_fd,
                                  .read_fd = read_fd,
                                  .seek_fd = seek_fd,
                                  .write_fd = write_fd},
                                 {.flags = StandardStream::writable,
                                  .fd = STDOUT_FILENO,
                                  .close_fd = close_fd,
                                  .read_fd = read_fd,
                                  .seek_fd = seek_fd,
                                  .write_fd = write_fd},
                                 {.flags = StandardStream::writable | StandardStream::unbuffered,
                                  .fd = STDERR_FILENO,
                                  .close_fd = close_fd,
                                  .read_fd = read_fd,
                                  .seek_fd = seek_fd,
                                  .write_fd = write_fd}};
std::array<std::recursive_mutex, 3> stream_locks;
std::mutex prompt_mutex;
bool prompt_requested{};
unsigned output_lock_depth{};
std::array<std::array<u8, 1024>, 2> buffers;
std::array<u8, 1024> input_pushback;
u8* saved_input_next{};

struct FlushOnExit
{
    ~FlushOnExit()
    {
        (void)files[1].flush();
    }
} flush_on_exit;

bool reserve_line(char** line, usize& capacity, usize required) noexcept
{
    if (required <= capacity)
    {
        return true;
    }
    const auto size = std::bit_ceil(required);
    const auto saved_errno = errno;
    auto* replacement = static_cast<char*>(std::realloc(*line, size));
    finish_io_call(saved_errno, !replacement);
    if (!replacement)
    {
        return false;
    }
    *line = replacement;
    capacity = size;
    return true;
}

} // namespace

constinit void* standard_input_pointer = &files[0];
constinit void* standard_output_pointer = &files[1];
constinit void* standard_error_pointer = &files[2];

auto StandardStream::lookup(void* stream) noexcept -> StandardStream*
{
    for (auto& file : files)
    {
        if (&file == stream)
        {
            return &file;
        }
    }
    return nullptr;
}

void StandardStream::lock() noexcept
{
    stream_locks[this - files].lock();
    if (this == &files[1])
    {
        ++output_lock_depth;
    }
}

void StandardStream::flush_prompt(std::unique_lock<std::mutex>& handoff) noexcept
{
    if (flags & line_buffered)
    {
        handoff.unlock();
        const auto saved_error = *logic_compat_darwin_error();
        (void)flush_output();
        *logic_compat_darwin_error() = saved_error;
        handoff.lock();
    }
    // Stdout remained locked: this flush covers requests arriving during the write as well.
    prompt_requested = false;
}

void StandardStream::unlock() noexcept
{
    auto& stream_lock = stream_locks[this - files];
    if (this == &files[1] && --output_lock_depth == 0)
    {
        // Pair the last unlock with the reader's try-lock: a pending prompt cannot miss both.
        std::unique_lock handoff(prompt_mutex);
        if (prompt_requested)
        {
            flush_prompt(handoff);
        }
        stream_lock.unlock();
        return;
    }
    stream_lock.unlock();
}

void StandardStream::request_prompt_flush() noexcept
{
    // The caller holds stdin, possibly through an explicit guest flockfile. Never wait for stdout.
    std::unique_lock handoff(prompt_mutex);
    const std::unique_lock output_lock(stream_locks[1], std::try_to_lock);
    if (output_lock)
    {
        files[1].flush_prompt(handoff);
    }
    else
    {
        prompt_requested = true;
    }
}

auto StandardStream::allow(i16 mode) noexcept -> bool
{
    if ((flags & mode) != 0)
    {
        return true;
    }
    flags |= failed;
    *logic_compat_darwin_error() = darwin_ebadf;
    return false;
}

void StandardStream::prepare_buffer() noexcept
{
    if (buffer.base)
    {
        return;
    }
    if (flags & unbuffered)
    {
        buffer = {&unbuffered_byte, 1};
    }
    else
    {
        auto& storage = buffers[this - files];
        buffer = {storage.data(), static_cast<i32>(storage.size())};
        const auto saved_errno = errno;
        if (::isatty(fd))
        {
            flags |= line_buffered;
            if (flags & writable)
            {
                line_buffer_limit = -buffer.size;
            }
        }
        errno = saved_errno;
    }
    next = buffer.base;
    if (flags & writable)
    {
        reset_write_space();
    }
}

void StandardStream::reset_write_space() noexcept
{
    const auto used = static_cast<i32>(next - buffer.base);
    write_space = ((flags & (unbuffered | line_buffered)) ? 0 : buffer.size) - used;
}

auto StandardStream::write_bytes(const u8* data, usize bytes) noexcept -> usize
{
    usize written = 0;
    while (written < bytes)
    {
        const auto size = std::min<usize>(bytes - written, std::numeric_limits<i32>::max());
        const auto result =
            write_fd(cookie, reinterpret_cast<const char*>(data + written), static_cast<i32>(size));
        if (result <= 0)
        {
            if (result == 0)
            {
                *logic_compat_darwin_error() = darwin_eio;
            }
            flags |= failed;
            break;
        }
        written += static_cast<usize>(result);
    }
    return written;
}

auto StandardStream::flush_output() noexcept -> i32
{
    if (!buffer.base || next == buffer.base)
    {
        return 0;
    }
    const auto size = static_cast<usize>(next - buffer.base);
    const auto written = write_bytes(buffer.base, size);
    const auto remaining = size - written;
    std::memmove(buffer.base, buffer.base + written, remaining);
    next = buffer.base + remaining;
    reset_write_space();
    return remaining ? EOF : 0;
}

auto StandardStream::write(const void* source, usize bytes) noexcept -> usize
{
    const std::scoped_lock guard(*this);
    if (!allow(writable))
    {
        return 0;
    }
    prepare_buffer();
    const auto* data = static_cast<const u8*>(source);
    if (flags & unbuffered)
    {
        return write_bytes(data, bytes);
    }
    usize accepted = 0;
    while (accepted < bytes)
    {
        const auto space = static_cast<usize>(buffer.base + buffer.size - next);
        auto count = std::min(space, bytes - accepted);
        const auto* start = data + accepted;
        const auto* newline = flags & line_buffered
                                  ? static_cast<const u8*>(std::memchr(start, '\n', count))
                                  : nullptr;
        if (newline)
        {
            count = static_cast<usize>(newline - start) + 1;
        }
        std::memcpy(next, start, count);
        next += count;
        reset_write_space();
        if ((newline || count == space) && flush_output() != 0)
        {
            // Keep previously accepted bytes queued. The caller can retry the unaccepted suffix.
            const auto pending = static_cast<usize>(next - buffer.base);
            const auto unaccepted = std::min(pending, count);
            next -= unaccepted;
            reset_write_space();
            accepted += count - unaccepted;
            break;
        }
        accepted += count;
    }
    return accepted;
}

auto StandardStream::refill() noexcept -> bool
{
    if (read_space <= 0)
    {
        read_space = 0;
        restore_read_buffer();
    }
    if (read_space > 0)
    {
        return true;
    }
    if (!allow(readable) || (flags & end_of_file))
    {
        return false;
    }
    prepare_buffer();
    if (flags & line_buffered)
    {
        request_prompt_flush();
    }
    next = buffer.base;
    const auto count = read_fd(cookie, reinterpret_cast<char*>(next), buffer.size);
    if (count <= 0)
    {
        read_space = 0;
        flags |= count == 0 ? end_of_file : failed;
        return false;
    }
    read_space = count;
    return true;
}

void StandardStream::restore_read_buffer() noexcept
{
    if (pushback.base)
    {
        next = saved_input_next;
        read_space = saved_read_space;
        pushback = {};
        saved_input_next = nullptr;
        saved_read_space = 0;
    }
}

auto StandardStream::read(void* destination, usize size) noexcept -> usize
{
    const std::scoped_lock guard(*this);
    auto* data = static_cast<u8*>(destination);
    usize received = 0;
    while (received < size && refill())
    {
        const auto count = std::min(size - received, static_cast<usize>(read_space));
        std::memcpy(data + received, next, count);
        next += count;
        read_space -= static_cast<i32>(count);
        received += count;
    }
    return received;
}

auto StandardStream::put_back(i32 character) noexcept -> i32
{
    const std::scoped_lock guard(*this);
    if (character == EOF || !allow(readable))
    {
        return EOF;
    }
    prepare_buffer();
    if (!pushback.base)
    {
        saved_input_next = next;
        saved_read_space = read_space;
        pushback = {input_pushback.data(), static_cast<i32>(input_pushback.size())};
        next = pushback.base + pushback.size;
        read_space = 0;
    }
    if (next == pushback.base)
    {
        return EOF;
    }
    ++read_space;
    flags &= ~end_of_file;
    return *--next = static_cast<u8>(character);
}

auto StandardStream::flush() noexcept -> i32
{
    const std::scoped_lock guard(*this);
    if (flags & writable)
    {
        return flush_output();
    }
    const auto unread = read_space + saved_read_space;
    if (unread > 0)
    {
        const auto saved_error = *logic_compat_darwin_error();
        if (seek_fd(cookie, -unread, SEEK_CUR) < 0)
        {
            if (*logic_compat_darwin_error() != 29) // ESPIPE: unread bytes must stay in the buffer.
            {
                return EOF;
            }
            *logic_compat_darwin_error() = saved_error;
            return 0;
        }
        restore_read_buffer();
        read_space = 0;
        next = buffer.base;
    }
    return 0;
}

auto flush_standard_streams() noexcept -> i32
{
    i32 status = 0;
    for (auto& file : files)
    {
        if (file.flush() != 0)
        {
            status = EOF;
        }
    }
    return status;
}

auto StandardStream::close() noexcept -> i32
{
    const std::scoped_lock guard(*this);
    const auto flush_status = flags & writable ? flush_output() : 0;
    const auto status = close_fd(cookie);
    restore_read_buffer();
    flags = 0;
    fd = -1;
    read_space = write_space = line_buffer_limit = 0;
    next = nullptr;
    buffer = {};
    return status == 0 ? flush_status : status;
}

auto StandardStream::seek(i64 offset, i32 origin) noexcept -> i32
{
    const std::scoped_lock guard(*this);
    if ((flags & writable) && flush_output() != 0)
    {
        return -1;
    }
    if (origin == SEEK_CUR &&
        __builtin_sub_overflow(offset, read_space + saved_read_space, &offset))
    {
        *logic_compat_darwin_error() = 84;
        return -1;
    }
    if (seek_fd(cookie, offset, origin) < 0)
    {
        return -1;
    }
    restore_read_buffer();
    read_space = 0;
    next = buffer.base;
    flags &= ~end_of_file;
    return 0;
}

auto StandardStream::tell() noexcept -> i64
{
    const std::scoped_lock guard(*this);
    auto offset = seek_fd(cookie, 0, SEEK_CUR);
    if (offset < 0)
    {
        return -1;
    }
    const i64 adjustment =
        (flags & writable) && buffer.base ? next - buffer.base : -(read_space + saved_read_space);
    if (__builtin_add_overflow(offset, adjustment, &offset))
    {
        *logic_compat_darwin_error() = 84;
        return -1;
    }
    return offset;
}

auto StandardStream::print(const char* format, std::va_list arguments) noexcept -> i32
{
    const std::scoped_lock guard(*this);
    if (!allow(writable))
    {
        return EOF;
    }
    prepare_buffer();
    char* text = nullptr;
    const auto saved_errno = errno;
    const auto result = flags & unbuffered ? ::vdprintf(fd, format, arguments)
                                           : ::vasprintf(&text, format, arguments);
    finish_io_call(saved_errno, result < 0);
    if (result < 0)
    {
        flags |= failed;
        return EOF;
    }
    if (!text)
    {
        return result;
    }
    const auto written = write(text, static_cast<usize>(result));
    std::free(text);
    return written == static_cast<usize>(result) ? result : EOF;
}

auto StandardStream::read_line(char** line, usize* capacity) noexcept -> i64
{
    const std::scoped_lock guard(*this);
    if (!line || !capacity)
    {
        flags |= failed;
        *logic_compat_darwin_error() = darwin_einval;
        return -1;
    }
    if (!*line)
    {
        *capacity = 0;
    }
    usize length = 0;
    while (refill())
    {
        const auto* newline = static_cast<const u8*>(std::memchr(next, '\n', read_space));
        const auto count =
            newline ? static_cast<usize>(newline - next) + 1 : static_cast<usize>(read_space);
        if (length + count > static_cast<usize>(std::numeric_limits<i64>::max()))
        {
            flags |= failed;
            *logic_compat_darwin_error() = 84;
            return -1;
        }
        if (!reserve_line(line, *capacity, length + count + 1))
        {
            flags |= failed;
            return -1;
        }
        std::memcpy(*line + length, next, count);
        next += count;
        read_space -= static_cast<i32>(count);
        length += count;
        (*line)[length] = '\0';
        if (newline)
        {
            return static_cast<i64>(length);
        }
    }
    if (flags & failed)
    {
        return -1;
    }
    if (!reserve_line(line, *capacity, length + 1))
    {
        flags |= failed;
        return -1;
    }
    (*line)[length] = '\0';
    return length ? static_cast<i64>(length) : -1;
}

} // namespace logic_compat::darwin
