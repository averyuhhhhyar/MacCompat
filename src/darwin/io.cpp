// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include <cerrno>
#include <type_traits>

#include <sys/syscall.h>
#include <unistd.h>

namespace
{

constinit thread_local int darwin_errno = 0;
constexpr int darwin_eio = 5;

constexpr int translate_write_error(int host_error) noexcept
{
    switch (host_error)
    {
    case EPERM:
        return 1;
    case EINTR:
        return 4;
    case ENXIO:
        return 6;
    case EBADF:
        return 9;
    case EFAULT:
        return 14;
    case EINVAL:
        return 22;
    case EFBIG:
        return 27;
    case ENOSPC:
        return 28;
    case EPIPE:
        return 32;
    case EAGAIN:
        return 35;
    case EDESTADDRREQ:
        return 39;
    case EDQUOT:
        return 69;
    default:
        return darwin_eio;
    }
}

} // namespace

int* logic_compat_darwin_error() noexcept
{
    return &darwin_errno;
}

std::int64_t logic_compat_darwin_write(int descriptor, const void* buffer,
                                       std::size_t length) noexcept
{
    static_assert(std::is_same_v<long, std::int64_t>);
    const auto saved_errno = errno;
    // Until a guest pthread cancellation contract exists, do not inherit the
    // host libc write cancellation point across the guest boundary.
    const auto result = ::syscall(SYS_write, descriptor, buffer, length);
    if (result == -1)
    {
        darwin_errno = translate_write_error(errno);
    }
    errno = saved_errno;
    return result;
}
