// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include <cerrno>
#include <limits>
#include <string_view>
#include <type_traits>

#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace
{

using logic_compat::i32;
using logic_compat::i64;

constinit thread_local i32 darwin_errno = 0;
constexpr i32 darwin_eio = 5;
constexpr i32 darwin_ebadf = 9;
constexpr i32 darwin_efault = 14;
constexpr i32 darwin_einval = 22;

constexpr auto translate_io_error(i32 host_error) noexcept -> i32
{
    switch (host_error)
    {
    case EPERM:
        return 1;
    case ENOENT:
        return 2;
    case EINTR:
        return 4;
    case ENXIO:
        return 6;
    case EBADF:
        return darwin_ebadf;
    case ENOMEM:
        return 12;
    case EACCES:
        return 13;
    case EFAULT:
        return darwin_efault;
    case ENOTDIR:
        return 20;
    case EISDIR:
        return 21;
    case EINVAL:
        return darwin_einval;
    case ENFILE:
        return 23;
    case EMFILE:
        return 24;
    case EFBIG:
        return 27;
    case ENOSPC:
        return 28;
    case EROFS:
        return 30;
    case EPIPE:
        return 32;
    case EAGAIN:
        return 35;
    case EDESTADDRREQ:
        return 39;
    case EOPNOTSUPP:
        return 45;
    case ELOOP:
        return 62;
    case ENAMETOOLONG:
        return 63;
    case EDQUOT:
        return 69;
    case EOVERFLOW:
        return 84;
    default:
        return darwin_eio;
    }
}

void finish_io_call(i32 saved_errno, bool failed) noexcept
{
    if (failed)
    {
        darwin_errno = translate_io_error(errno);
    }
    errno = saved_errno;
}

template <typename... Arguments>
auto descriptor_syscall(i64 number, Arguments... arguments) noexcept -> i64
{
    static_assert(std::is_same_v<std::remove_reference_t<decltype(errno)>, i32>);
    static_assert(std::is_same_v<decltype(::syscall(number, arguments...)), i64>);
    const i32 saved_errno = errno;
    // Guest pthread cancellation is not implemented.
    const auto result = ::syscall(number, arguments...);
    finish_io_call(saved_errno, result == -1);
    return result;
}

} // namespace

auto logic_compat_darwin_error() noexcept -> i32*
{
    return &darwin_errno;
}

auto logic_compat_darwin_write(i32 descriptor, const void* buffer,
                               logic_compat::usize length) noexcept -> i64
{
    return descriptor_syscall(SYS_write, descriptor, buffer, length);
}

auto logic_compat::darwin::close_descriptor(i32 descriptor) noexcept -> i32
{
    // Linux can release the descriptor before reporting an error.
    return static_cast<i32>(descriptor_syscall(SYS_close, descriptor));
}

auto logic_compat::darwin::change_descriptor_owner(i32 descriptor, u32 owner, u32 group) noexcept
    -> i32
{
    static_assert(std::is_same_v<uid_t, u32> && std::is_same_v<gid_t, u32>);
    if (descriptor < 0)
    {
        // A guest descriptor must never become Linux's AT_FDCWD.
        darwin_errno = darwin_ebadf;
        return -1;
    }
    // Sparkle changes symlink ownership through an O_SYMLINK descriptor.
    return static_cast<i32>(
        descriptor_syscall(SYS_fchownat, descriptor, "", owner, group, AT_EMPTY_PATH));
}

auto logic_compat::darwin::open_stream(const char* path, const char* mode) noexcept -> std::FILE*
{
    if (!path || !mode)
    {
        darwin_errno = darwin_efault;
        return nullptr;
    }
    const std::string_view requested(mode);
    if (requested != "r" && requested != "rb" && requested != "w" && requested != "wb")
    {
        darwin_errno = darwin_einval;
        return nullptr;
    }
    const i32 saved_errno = errno;
    auto* const stream = std::fopen(path, mode);
    finish_io_call(saved_errno, !stream);
    return stream;
}

auto logic_compat::darwin::close_stream(std::FILE* stream) noexcept -> i32
{
    static_assert(EOF == -1);
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return EOF;
    }
    const i32 saved_errno = errno;
    const auto result = std::fclose(stream);
    finish_io_call(saved_errno, result == EOF);
    return result;
}

auto logic_compat::darwin::stream_descriptor(std::FILE* stream) noexcept -> i32
{
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return -1;
    }
    const i32 saved_errno = errno;
    const auto result = ::fileno(stream);
    finish_io_call(saved_errno, result == -1);
    return result;
}

auto logic_compat::darwin::write_stream(const void* data, usize size, usize count,
                                        std::FILE* stream) noexcept -> usize
{
    if (size == 0 || count == 0)
    {
        return 0;
    }
    if (!stream || !data)
    {
        darwin_errno = darwin_efault;
        return 0;
    }
    if (count > std::numeric_limits<usize>::max() / size)
    {
        darwin_errno = darwin_einval;
        return 0;
    }
    const i32 saved_errno = errno;
    errno = 0;
    const auto written = std::fwrite(data, size, count, stream);
    finish_io_call(saved_errno, written != count);
    return written;
}
