// SPDX-License-Identifier: GPL-3.0-or-later
#include "statfs_internal.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <linux/magic.h>
#include <linux/mount.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/sysmacros.h>
#include <sys/uio.h>
#include <unistd.h>

namespace
{
struct Statfs64
{
    u32 block_size;
    i32 io_size;
    u64 blocks, free_blocks, available_blocks, files, free_files;
    i32 fsid[2];
    u32 owner, type, flags, subtype;
    char type_name[16], mounted_on[1024], mounted_from[1024];
    u32 extended_flags, reserved[7];
};
static_assert(sizeof(Statfs64) == 2168 && alignof(Statfs64) == 8);
static_assert(offsetof(Statfs64, fsid) == 48 && offsetof(Statfs64, flags) == 64);
static_assert(offsetof(Statfs64, type_name) == 72 && offsetof(Statfs64, mounted_on) == 88 &&
              offsetof(Statfs64, mounted_from) == 1112 &&
              offsetof(Statfs64, extended_flags) == 2136);

constexpr auto next_field(std::string_view& line) -> std::string_view
{
    const auto field = line.substr(0, line.find(' '));
    line.remove_prefix(std::min(line.size(), field.size() + 1));
    return field;
}

template <usize N> constexpr void copy_mount_name(char (&out)[N], std::string_view field)
{
    usize used = 0;
    while (!field.empty() && used < N - 1)
    {
        char ch = field.front();
        if (ch == '\\' && field.size() >= 4 && field[1] >= '0' && field[1] <= '3' &&
            field[2] >= '0' && field[2] <= '7' && field[3] >= '0' && field[3] <= '7')
        {
            ch = static_cast<char>((field[1] - '0') * 64 + (field[2] - '0') * 8 + field[3] - '0');
            field.remove_prefix(3);
        }
        out[used++] = ch;
        field.remove_prefix(1);
    }
    out[used] = '\0';
}

constexpr bool copy_mount_source(std::string_view fields, Statfs64& result)
{
    const auto source = next_field(fields);
    if (fields.empty())
    {
        return false; // missing superblock options
    }
    copy_mount_name(result.mounted_from, source);
    return true;
}

static_assert(
    []
    {
        Statfs64 mount{};
        return copy_mount_source("tmpfs rw", mount) &&
               std::string_view(mount.mounted_from) == "tmpfs" && copy_mount_source(" rw", mount) &&
               mount.mounted_from[0] == '\0';
    }());

auto describe_mount(u64 id, Statfs64& result) -> i32
{
    std::ifstream table("/proc/thread-self/mountinfo");
    if (!table.is_open())
    {
        return errno ? errno : EIO;
    }
    const auto wanted = std::to_string(id);
    errno = 0;
    for (std::string line; std::getline(table, line);)
    {
        std::string_view fields(line);
        if (next_field(fields) != wanted)
        {
            continue;
        }
        next_field(fields); // parent mount ID
        next_field(fields); // device
        next_field(fields); // root within filesystem
        const auto point = next_field(fields);
        const auto separator = fields.find(" - ");
        if (point.empty() || separator == fields.npos)
        {
            return EIO;
        }
        fields.remove_prefix(separator + 3);
        const auto type = next_field(fields);
        if (type.empty() || !copy_mount_source(fields, result))
        {
            return EIO;
        }
        copy_mount_name(result.type_name, type);
        copy_mount_name(result.mounted_on, point);
        // Only assert MNT_LOCAL for filesystems known to store their data locally.
        constexpr std::array<std::string_view, 10> local{
            "ext2", "ext3", "ext4", "xfs", "btrfs", "tmpfs", "ramfs", "proc", "sysfs", "devtmpfs"};
        if (std::ranges::find(local, type) != local.end())
        {
            result.flags |= 0x1000;
        }
        return 0;
    }
    return table.bad() && errno ? errno : EIO;
}

constexpr auto mount_flags(long host) noexcept -> u32
{
    return (host & ST_RDONLY ? 1U : 0U) | (host & ST_SYNCHRONOUS ? 2U : 0U) |
           (host & ST_NOEXEC ? 4U : 0U) | (host & ST_NOSUID ? 8U : 0U) |
           (host & ST_NODEV ? 16U : 0U) | (host & ST_NOATIME ? 0x10000000U : 0U);
}
static_assert(mount_flags(ST_NOSUID) == 8 && mount_flags(ST_RDONLY | ST_NOSUID) == 9);

auto statfs_for_descriptor(i32 descriptor, const struct statfs& host, void* output) noexcept -> i32
{
    struct statx identity;
    if (::statx(descriptor, "", AT_EMPTY_PATH, STATX_MNT_ID, &identity) < 0)
    {
        return errno;
    }
    if (!(identity.stx_mask & STATX_MNT_ID))
    {
        return EOPNOTSUPP;
    }
    const auto block_size = host.f_frsize ? host.f_frsize : host.f_bsize;
    if (block_size < 0 || block_size > std::numeric_limits<u32>::max() || host.f_bsize < 0 ||
        host.f_bsize > std::numeric_limits<i32>::max())
    {
        return EOVERFLOW;
    }
    Statfs64 result{};
    result.block_size = static_cast<u32>(block_size);
    result.io_size = static_cast<i32>(host.f_bsize);
    result.blocks = host.f_blocks;
    result.free_blocks = host.f_bfree;
    result.available_blocks = host.f_bavail;
    result.files = host.f_files;
    result.free_files = host.f_ffree;
    const u64 device = makedev(identity.stx_dev_major, identity.stx_dev_minor);
    result.fsid[0] = static_cast<i32>(device);
    result.fsid[1] = static_cast<i32>(device >> 32);
    // statfs(2) specifies -1 for undefined fields. Linux has no Darwin
    // VFS type number or subtype, and mountinfo does not identify the mounter.
    result.owner = result.type = result.subtype = std::numeric_limits<u32>::max();
    result.flags = mount_flags(host.f_flags);
    try
    {
        if (const auto error = describe_mount(identity.stx_mnt_id, result))
        {
            return error;
        }
    }
    catch (const std::bad_alloc&)
    {
        return ENOMEM;
    }
    iovec local{&result, sizeof(result)}, guest{output, sizeof(result)};
    const auto copied = ::process_vm_writev(::getpid(), &local, 1, &guest, 1, 0);
    if (copied < 0)
    {
        return errno;
    }
    return copied == sizeof(result) ? 0 : EFAULT;
}

auto query_and_close(int descriptor, void* output, bool* needs_automount = nullptr) noexcept -> i32
{
    if (descriptor < 0)
    {
        return errno;
    }
    struct statfs host;
    i32 error = 0;
    if (::fstatfs(descriptor, &host) < 0)
    {
        error = errno;
    }
    else if (needs_automount && host.f_type == AUTOFS_SUPER_MAGIC)
    {
        *needs_automount = true;
    }
    else
    {
        error = statfs_for_descriptor(descriptor, host, output);
    }
    ::close(descriptor);
    return error;
}

auto restricted_status(const char* path, void* output) noexcept -> i32
{
    for (unsigned attempt = 0; attempt < 3; ++attempt)
    {
        bool needs_automount = false;
        const auto error =
            query_and_close(::open(path, O_PATH | O_CLOEXEC), output, &needs_automount);
        if (!needs_automount)
        {
            return error;
        }
        // LOOKUP_DIRECTORY triggers terminal directory automounts even with O_PATH.
        const int mounted = ::open(path, O_PATH | O_DIRECTORY | O_CLOEXEC);
        if (mounted >= 0 || errno != ENOTDIR)
        {
            return query_and_close(mounted, output);
        }
        // The name may now refer to a regular file. Retry the unrestricted type.
    }
    return EAGAIN;
}
} // namespace

auto logic_compat::darwin::read_statfs64(const char* path, void* output) noexcept -> i32
{
    // Snapshot at most Darwin MAXPATHLEN without dereferencing a guest pointer.
    char name[1024];
    iovec local{name, sizeof(name)}, guest{const_cast<char*>(path), sizeof(name)};
    const auto length = ::process_vm_readv(::getpid(), &local, 1, &guest, 1, 0);
    if (length < 0)
    {
        return errno;
    }
    if (!std::memchr(name, '\0', static_cast<usize>(length)))
    {
        return length == sizeof(name) ? ENAMETOOLONG : EFAULT;
    }
    // A non-cloning open_tree follows and triggers terminal automounts and
    // returns an O_PATH descriptor for either a file or a directory.
    const auto descriptor =
        static_cast<int>(::syscall(SYS_open_tree, AT_FDCWD, name, OPEN_TREE_CLOEXEC));
    if (descriptor < 0 && (errno == ENOSYS || errno == EPERM || errno == EACCES))
    {
        return restricted_status(name, output);
    }
    return query_and_close(descriptor, output);
}
