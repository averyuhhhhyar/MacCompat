// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/file_status.hpp>
#include <logic_compat/darwin/io.hpp>

#include "file_status.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <limits>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>

namespace
{
struct Timestamp
{
    i64 seconds, nanoseconds;
};

struct FileStatus64
{
    i32 device;
    u16 mode, links;
    u64 inode;
    u32 owner, group;
    i32 special_device;
    u32 padding;
    Timestamp access, modification, change, birth;
    i64 size, blocks;
    i32 block_size;
    u32 flags, generation;
    i32 spare;
    std::array<i64, 2> reserved;
};

static_assert(sizeof(FileStatus64) == 144 && alignof(FileStatus64) == 8);
static_assert(offsetof(FileStatus64, mode) == 4 && offsetof(FileStatus64, inode) == 8 &&
              offsetof(FileStatus64, special_device) == 24 &&
              offsetof(FileStatus64, access) == 32 && offsetof(FileStatus64, birth) == 80 &&
              offsetof(FileStatus64, size) == 96 && offsetof(FileStatus64, flags) == 116 &&
              offsetof(FileStatus64, reserved) == 128);

static_assert(S_IFMT == 0170000 && S_IFSOCK == 0140000 && S_IFLNK == 0120000 &&
              S_IFREG == 0100000 && S_IFBLK == 0060000 && S_IFDIR == 0040000 &&
              S_IFCHR == 0020000 && S_IFIFO == 0010000);
static_assert(S_ISUID == 04000 && S_ISGID == 02000 && S_ISVTX == 01000 && S_IRWXU == 0700 &&
              S_IRWXG == 0070 && S_IRWXO == 0007);

bool encode_device(u32 major, u32 minor, i32& result) noexcept
{
    if (major > 0xfff || minor > 0xfffff)
    {
        return false;
    }
    // Put the high four Linux major bits in the space above Linux's 20-bit minor.
    result = std::bit_cast<i32>(((major & 0xffU) << 24) | ((major >> 8) << 20) | minor);
    return result != -1; // Darwin NODEV is not a device identity.
}

auto timestamp(const statx_timestamp& time) noexcept -> Timestamp
{
    return {time.tv_sec, time.tv_nsec};
}

auto status_flags(const struct statx& host) noexcept -> u32
{
    const auto flags = host.stx_attributes & host.stx_attributes_mask;
    // Linux requires CAP_LINUX_IMMUTABLE to change either restriction.
    return (flags & STATX_ATTR_NODUMP ? 0x1U : 0U) |
           (flags & STATX_ATTR_IMMUTABLE ? 0x20000U : 0U) |
           (flags & STATX_ATTR_APPEND ? 0x40000U : 0U);
}

auto query_status(i32 descriptor, const char* path, i32 flags, void* output) noexcept -> i32
{
    struct statx host{};
    if (::statx(descriptor, path, flags, STATX_BASIC_STATS | STATX_BTIME, &host) < 0)
    {
        return errno;
    }
    return logic_compat::darwin::copy_file_status(host, output);
}

auto finish_status(i32 saved_errno, i32 error) noexcept -> i32
{
    errno = error;
    logic_compat::darwin::finish_io_call(saved_errno, error != 0);
    return error ? -1 : 0;
}

auto query_path(const char* path, i32 flags, void* output) noexcept -> i32
{
    const i32 saved_errno = errno;
    // Darwin MAXPATHLEN includes the NUL. Do not fault in the next guest page after it.
    char name[1024];
    const auto page_size = static_cast<usize>(::getpagesize());
    usize copied = 0;
    while (copied < sizeof(name))
    {
        const auto address = reinterpret_cast<uptr>(path) + copied;
        const auto chunk = std::min(page_size - address % page_size, sizeof(name) - copied);
        iovec local{name + copied, chunk}, remote{reinterpret_cast<void*>(address), chunk};
        const auto length = ::process_vm_readv(::getpid(), &local, 1, &remote, 1, 0);
        if (length < 0)
        {
            return finish_status(saved_errno, errno);
        }
        if (std::memchr(local.iov_base, '\0', static_cast<usize>(length)))
        {
            return finish_status(saved_errno, query_status(AT_FDCWD, name, flags, output));
        }
        if (static_cast<usize>(length) != chunk)
        {
            return finish_status(saved_errno, EFAULT);
        }
        copied += chunk;
    }
    return finish_status(saved_errno, ENAMETOOLONG);
}
} // namespace

auto logic_compat::darwin::copy_file_status(const struct statx& host, void* output) noexcept -> i32
{
    // On SB_NOATIME Linux clears STATX_ATIME but returns the same dummy time as stat(2).
    constexpr auto required = STATX_BASIC_STATS & ~(STATX_ATIME | STATX_NLINK);
    if ((host.stx_mask & required) != required)
    {
        return EOPNOTSUPP;
    }
    if ((host.stx_mode & S_IFMT) == 0)
    {
        // Some Linux-only descriptors, such as eventfds, have no file type.
        return EBADF;
    }
    FileStatus64 result{};
    if (!encode_device(host.stx_dev_major, host.stx_dev_minor, result.device) ||
        !std::in_range<i64>(host.stx_size) || !std::in_range<i64>(host.stx_blocks) ||
        !std::in_range<i32>(host.stx_blksize))
    {
        return EOVERFLOW;
    }
    if ((S_ISCHR(host.stx_mode) || S_ISBLK(host.stx_mode)) &&
        !encode_device(host.stx_rdev_major, host.stx_rdev_minor, result.special_device))
    {
        return EOVERFLOW;
    }
    result.mode = host.stx_mode;
    // XNU vn_stat reports one link if the count is unavailable and saturates large counts.
    result.links =
        (host.stx_mask & STATX_NLINK)
            ? static_cast<u16>(std::min<u32>(host.stx_nlink, std::numeric_limits<u16>::max()))
            : 1;
    result.inode = host.stx_ino;
    result.owner = host.stx_uid;
    result.group = host.stx_gid;
    result.access = timestamp(host.stx_atime);
    result.modification = timestamp(host.stx_mtime);
    result.change = timestamp(host.stx_ctime);
    if (host.stx_mask & STATX_BTIME)
    {
        result.birth = timestamp(host.stx_btime);
    }
    result.size = static_cast<i64>(host.stx_size);
    result.blocks = static_cast<i64>(host.stx_blocks);
    result.block_size = static_cast<i32>(host.stx_blksize);
    result.flags = status_flags(host);

    iovec local{&result, sizeof(result)}, remote{output, sizeof(result)};
    const auto written = ::process_vm_writev(::getpid(), &local, 1, &remote, 1, 0);
    if (written < 0)
    {
        return errno;
    }
    return written == sizeof(result) ? 0 : EFAULT;
}

auto logic_compat::darwin::file_status(const char* path, void* output) noexcept -> i32
{
    return query_path(path, 0, output);
}

auto logic_compat::darwin::link_status(const char* path, void* output) noexcept -> i32
{
    return query_path(path, AT_SYMLINK_NOFOLLOW, output);
}

auto logic_compat::darwin::descriptor_status(i32 descriptor, void* output) noexcept -> i32
{
    const i32 saved_errno = errno;
    // In particular, fstat(-100) must not select Linux AT_FDCWD.
    return finish_status(
        saved_errno, descriptor < 0 ? EBADF : query_status(descriptor, "", AT_EMPTY_PATH, output));
}
