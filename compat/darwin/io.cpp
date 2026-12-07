// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include "io_internal.hpp"
#include "standard_stream.hpp"
#include "statfs_internal.hpp"

#include <array>
#include <bit>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace
{

constinit thread_local i32 darwin_errno = 0;
constexpr i32 darwin_eperm = 1;
using logic_compat::darwin::darwin_ebadf;
using logic_compat::darwin::darwin_einval;
using logic_compat::darwin::darwin_eio;
constexpr i32 darwin_efault = 14;
constexpr i32 darwin_erange = 34;
constexpr i32 darwin_enametoolong = 63;
constexpr i32 darwin_enoattr = 93;
constexpr i32 darwin_o_shlock = 0x10;
constexpr i32 darwin_o_exlock = 0x20;
constexpr i32 darwin_o_creat = 0x200;
constexpr i32 darwin_o_symlink = 0x200000;
constexpr i32 darwin_o_cloexec = 0x1000000;
constexpr i32 darwin_xattr_nofollow = 0x0001;
constexpr usize darwin_xattr_max_name_length = 127;
constexpr std::string_view host_xattr_prefix = "user.";
using HostXattrName = std::array<char, host_xattr_prefix.size() + darwin_xattr_max_name_length + 1>;

struct OpenFlag
{
    i32 guest;
    i32 host;
};

constexpr std::array open_flags{
    OpenFlag{0x4, O_NONBLOCK},
    OpenFlag{0x8, O_APPEND},
    OpenFlag{0x100, O_NOFOLLOW},
    OpenFlag{darwin_o_creat, O_CREAT},
    OpenFlag{0x400, O_TRUNC},
    OpenFlag{0x800, O_EXCL},
    OpenFlag{0x20000, O_NOCTTY},
    OpenFlag{0x100000, O_DIRECTORY},
    OpenFlag{darwin_o_cloexec, O_CLOEXEC},
};

constexpr auto translate_io_error(i32 host_error) noexcept -> i32
{
    switch (host_error)
    {
    case EPERM:
        return darwin_eperm;
    case ENOENT:
        return 2;
    case EINTR:
        return 4;
    case ENXIO:
        return 6;
    case E2BIG:
        return 7;
    case EBADF:
        return darwin_ebadf;
    case ENOMEM:
        return 12;
    case EACCES:
        return 13;
    case EFAULT:
        return darwin_efault;
    case EEXIST:
        return 17;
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
    case ETXTBSY:
        return 26;
    case EFBIG:
        return 27;
    case ENOSPC:
        return 28;
    case ESPIPE:
        return 29;
    case EROFS:
        return 30;
    case EPIPE:
        return 32;
    case ERANGE:
        return darwin_erange;
    case EAGAIN:
        return 35;
    case EDESTADDRREQ:
        return 39;
    case EOPNOTSUPP:
        return 45;
    case ELOOP:
        return 62;
    case ENAMETOOLONG:
        return darwin_enametoolong;
    case EDQUOT:
        return 69;
    case ENOLCK:
        return 77;
    case EOVERFLOW:
        return 84;
    case ENODATA:
        return darwin_enoattr;
    default:
        return darwin_eio;
    }
}

auto valid_stream_transfer(const void* buffer, usize size, usize count, void* stream) noexcept
    -> bool
{
    if (size == 0 || count == 0)
    {
        return false;
    }
    if (!buffer || !stream)
    {
        darwin_errno = darwin_efault;
        return false;
    }
    if (count > std::numeric_limits<usize>::max() / size)
    {
        darwin_errno = darwin_einval;
        return false;
    }
    return true;
}

template <typename... Arguments> auto io_syscall(i64 number, Arguments... arguments) noexcept -> i64
{
    static_assert(std::is_same_v<std::remove_reference_t<decltype(errno)>, i32>);
    static_assert(std::is_same_v<decltype(::syscall(number, arguments...)), i64>);
    const i32 saved_errno = errno;
    // Guest pthread cancellation is not implemented.
    const auto result = ::syscall(number, arguments...);
    logic_compat::darwin::finish_io_call(saved_errno, result == -1);
    return result;
}

void close_preserving_errno(int fd) noexcept
{
    const int error = errno;
    ::syscall(SYS_close, fd);
    errno = error;
}

bool verify_mapped_owner(int fd) noexcept
{
    const int flags = ::fcntl(fd, F_GETFL);
    if (flags < 0)
    {
        return false;
    }
    // Only an off-to-on transition checks ownership in the mount's ID mapping.
    if ((flags & O_NOATIME) && ::fcntl(fd, F_SETFL, flags & ~O_NOATIME) < 0)
    {
        return false;
    }
    return ::fcntl(fd, F_SETFL, flags | O_NOATIME) == 0 && ::fcntl(fd, F_SETFL, flags) == 0;
}

int open_regular_reference(int fd, int flags) noexcept
{
    struct stat original{};
    if (::fstat(fd, &original) < 0)
    {
        return -1;
    }
    if (!S_ISREG(original.st_mode))
    {
        errno = S_ISLNK(original.st_mode) ? ELOOP : EOPNOTSUPP;
        return -1;
    }
    const bool check_owner = flags & O_CREAT;
    if (check_owner)
    {
        // A procfd reopen cannot authorize O_CREAT in the original sticky directory.
        // Linux's protected_regular check always permits the inode's filesystem owner.
        const auto fsuid = ::syscall(SYS_setfsuid, static_cast<uid_t>(-1));
        if (fsuid < 0 || original.st_uid != static_cast<uid_t>(fsuid))
        {
            errno = EACCES;
            return -1;
        }
    }
    char path[64];
    std::snprintf(path, sizeof(path), "/proc/thread-self/fd/%d", fd);
    const int reopened_flags = flags & ~(O_NOFOLLOW | O_CREAT | O_EXCL | O_TRUNC);
    // A writable open can copy up an OverlayFS file. Check mapped ownership
    // during may_open, before the filesystem's writable open handler runs.
    const bool guard_open = check_owner && (flags & O_ACCMODE) != O_RDONLY;
    const int open_mode = guard_open ? reopened_flags | O_NOATIME : reopened_flags;
    const int opened = static_cast<int>(::syscall(SYS_openat, AT_FDCWD, path, open_mode, 0));
    if (opened < 0)
    {
        return -1;
    }
    struct stat status{};
    if (::fstat(opened, &status) == 0)
    {
        if (status.st_dev != original.st_dev || status.st_ino != original.st_ino)
        {
            errno = EOPNOTSUPP;
        }
        else if (check_owner && status.st_uid != original.st_uid)
        {
            errno = EACCES;
        }
        else if (!check_owner)
        {
            return opened;
        }
        else if (guard_open ? ::fcntl(opened, F_SETFL, reopened_flags) == 0
                            : verify_mapped_owner(opened))
        {
            return opened;
        }
    }
    close_preserving_errno(opened);
    return -1;
}

int open_lock_target(const char* path, int flags, u32 mode, bool& truncate) noexcept
{
    const int pin_flags = O_PATH | O_CLOEXEC | (flags & (O_NOFOLLOW | O_DIRECTORY));
    constexpr int max_attempts = 8;
    for (int attempt = 0; attempt < max_attempts; ++attempt)
    {
        if (flags & O_CREAT)
        {
            const int created = static_cast<int>(
                ::syscall(SYS_openat, AT_FDCWD, path, (flags & ~O_TRUNC) | O_EXCL, mode));
            if (created >= 0)
            {
                truncate = false;
                return created;
            }
            if (errno != EEXIST || (flags & O_EXCL))
            {
                return -1;
            }
        }
        // O_PATH doesn't invoke a device's open method or wait on a FIFO or lease.
        const int pin = static_cast<int>(::syscall(SYS_openat, AT_FDCWD, path, pin_flags, 0));
        if (pin >= 0)
        {
            const int result = open_regular_reference(pin, flags);
            close_preserving_errno(pin);
            return result;
        }
        if (!(flags & O_CREAT) || errno != ENOENT)
        {
            return -1;
        }
        // Retry a vanished entry, but not a dangling final symlink.
        struct stat entry{};
        if (::fstatat(AT_FDCWD, path, &entry, AT_SYMLINK_NOFOLLOW) < 0)
        {
            if (errno != ENOENT)
            {
                return -1;
            }
        }
        else if (S_ISLNK(entry.st_mode))
        {
            errno = ENOENT;
            return -1;
        }
    }
    errno = EAGAIN;
    return -1;
}

int open_with_lock(const char* path, int flags, u32 mode, int lock_bits) noexcept
{
    bool truncate = flags & O_TRUNC;
    const int fd = open_lock_target(path, flags, mode, truncate);
    if (fd < 0)
    {
        return -1;
    }
    // XNU authorizes truncation separately from the returned fd's access mode.
    int writer = fd;
    if (truncate && (flags & O_ACCMODE) == O_RDONLY)
    {
        writer = open_regular_reference(fd, O_WRONLY | O_CLOEXEC | (flags & O_NONBLOCK));
        if (writer < 0)
        {
            close_preserving_errno(fd);
            return -1;
        }
    }
    int operation = (lock_bits & darwin_o_exlock) ? LOCK_EX : LOCK_SH;
    if (flags & O_NONBLOCK)
    {
        operation |= LOCK_NB;
    }
    const bool failed = ::syscall(SYS_flock, fd, operation) < 0 ||
                        (truncate && ::syscall(SYS_ftruncate, writer, 0) < 0);
    if (writer != fd)
    {
        close_preserving_errno(writer);
    }
    if (failed)
    {
        close_preserving_errno(fd);
        return -1;
    }
    return fd;
}

auto map_xattr_name(const char* name, HostXattrName& mapped) noexcept -> bool
{
    if (!name)
    {
        darwin_errno = darwin_efault;
        return false;
    }
    const auto length = ::strnlen(name, darwin_xattr_max_name_length + 1);
    if (length > darwin_xattr_max_name_length)
    {
        darwin_errno = darwin_enametoolong;
        return false;
    }
    // Prefix even names that look like Linux namespaces.
    std::memcpy(mapped.data(), host_xattr_prefix.data(), host_xattr_prefix.size());
    auto* const suffix = mapped.data() + host_xattr_prefix.size();
    std::memcpy(suffix, name, length);
    suffix[length] = '\0';
    if (std::string_view(suffix, length).starts_with("com.apple.system."))
    {
        darwin_errno = darwin_eperm;
        return false;
    }
    return true;
}

auto valid_vnode_xattr_name(std::string_view name) noexcept -> bool
{
    if (name.empty())
    {
        return false;
    }
    while (!name.empty())
    {
        const auto lead = static_cast<u8>(name.front());
        if (lead < 0x80)
        {
            name.remove_prefix(1);
            continue;
        }
        const auto width = static_cast<usize>(std::countl_one(lead));
        if (width < 2 || width > 4 || width > name.size())
        {
            return false;
        }
        u32 scalar = lead & (0x7fU >> width);
        for (usize i = 1; i < width; ++i)
        {
            const auto byte = static_cast<u8>(name[i]);
            if ((byte & 0xc0) != 0x80)
            {
                return false;
            }
            scalar = (scalar << 6) | (byte & 0x3f);
        }
        constexpr std::array<u32, 5> minimum{0, 0, 0x80, 0x800, 0x10000};
        // XNU's utf8_validatestr also excludes U+FFFE and U+FFFF.
        if (scalar < minimum[width] || scalar > 0x10ffff ||
            (scalar >= 0xd800 && scalar <= 0xdfff) || scalar == 0xfffe || scalar == 0xffff)
        {
            return false;
        }
        name.remove_prefix(width);
    }
    return true;
}

} // namespace

void logic_compat::darwin::finish_io_call(i32 saved_errno, bool failed) noexcept
{
    if (failed)
    {
        darwin_errno = translate_io_error(errno);
    }
    errno = saved_errno;
}

auto logic_compat_darwin_error() noexcept -> i32*
{
    return &darwin_errno;
}

auto logic_compat_darwin_write(i32 descriptor, const void* buffer, usize length) noexcept -> i64
{
    return io_syscall(SYS_write, descriptor, buffer, length);
}

auto logic_compat::darwin::read_descriptor(i32 descriptor, void* buffer, usize length) noexcept
    -> i64
{
    return io_syscall(SYS_read, descriptor, buffer, length);
}

auto logic_compat::darwin::close_descriptor(i32 descriptor) noexcept -> i32
{
    // Linux can release the descriptor before reporting an error.
    return static_cast<i32>(io_syscall(SYS_close, descriptor));
}

auto logic_compat::darwin::filesystem_status(const char* path, void* output) noexcept -> i32
{
    const auto saved_errno = errno;
    const auto error = read_statfs64(path, output);
    errno = saved_errno;
    if (error != 0)
    {
        darwin_errno = translate_io_error(error);
        return -1;
    }
    return 0;
}

auto logic_compat::darwin::open_path(const char* path, i32 flags, ...) noexcept -> i32
{
    constexpr i32 access_mask = 3;
    static_assert(O_RDONLY == 0 && O_WRONLY == 1 && O_RDWR == 2);
    const bool symlink = (flags & darwin_o_symlink) != 0;
    if ((flags & access_mask) == access_mask ||
        (symlink && (flags & ~(darwin_o_symlink | darwin_o_cloexec)) != 0))
    {
        darwin_errno = darwin_einval;
        return -1;
    }
    i32 translated = flags & access_mask;
    const i32 lock = flags & (darwin_o_shlock | darwin_o_exlock);
    i32 remaining = flags & ~(access_mask | darwin_o_symlink | lock);
    for (const auto [guest, host] : open_flags)
    {
        if ((remaining & guest) != 0)
        {
            translated |= host;
            remaining &= ~guest;
        }
    }
    if (remaining != 0)
    {
        darwin_errno = darwin_einval;
        return -1;
    }

    u32 mode = 0;
    if ((flags & darwin_o_creat) != 0)
    {
        std::va_list arguments;
        va_start(arguments, flags);
        mode = static_cast<u16>(va_arg(arguments, i32));
        va_end(arguments);
    }
    const i32 saved_errno = errno;
    if (lock)
    {
        const int result = open_with_lock(path, translated, mode, lock);
        finish_io_call(saved_errno, result == -1);
        return result;
    }
    auto result =
        ::syscall(SYS_openat, AT_FDCWD, path, symlink ? translated | O_NOFOLLOW : translated, mode);
    if (symlink && result == -1 && errno == ELOOP)
    {
        // Never follow a substituted final component between these calls.
        result = ::syscall(SYS_openat, AT_FDCWD, path,
                           O_PATH | O_NOFOLLOW | (translated & O_CLOEXEC), 0);
    }
    finish_io_call(saved_errno, result == -1);
    return static_cast<i32>(result);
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
    return static_cast<i32>(io_syscall(SYS_fchownat, descriptor, "", owner, group, AT_EMPTY_PATH));
}

auto logic_compat::darwin::get_extended_attribute(const char* path, const char* name, void* value,
                                                  usize size, u32 position, i32 options) noexcept
    -> i64
{
    if (position != 0 || (options & ~darwin_xattr_nofollow) != 0)
    {
        darwin_errno = darwin_einval;
        return -1;
    }
    HostXattrName mapped;
    if (!map_xattr_name(name, mapped))
    {
        return -1;
    }
    if (mapped[host_xattr_prefix.size()] == '\0')
    {
        darwin_errno = darwin_einval;
        return -1;
    }
    const auto result = io_syscall(options == 0 ? SYS_getxattr : SYS_lgetxattr, path, mapped.data(),
                                   value, value ? size : 0);
    // Linux uses the size for a query; Darwin uses the presence of a buffer.
    if (value && size == 0 && result > 0)
    {
        darwin_errno = darwin_erange;
        return -1;
    }
    return result;
}

auto logic_compat::darwin::remove_extended_attribute(const char* path, const char* name,
                                                     i32 options) noexcept -> i32
{
    if ((options & ~darwin_xattr_nofollow) != 0)
    {
        darwin_errno = darwin_einval;
        return -1;
    }
    HostXattrName mapped;
    if (!map_xattr_name(name, mapped))
    {
        return -1;
    }
    if (!valid_vnode_xattr_name(mapped.data() + host_xattr_prefix.size()))
    {
        // Darwin resolves the path before validating the name on the vnode.
        struct stat status{};
        if (io_syscall(SYS_newfstatat, AT_FDCWD, path, &status,
                       options == 0 ? 0 : AT_SYMLINK_NOFOLLOW) == 0)
        {
            darwin_errno =
                S_ISCHR(status.st_mode) || S_ISBLK(status.st_mode) ? darwin_eperm : darwin_einval;
        }
        return -1;
    }
    return static_cast<i32>(
        io_syscall(options == 0 ? SYS_removexattr : SYS_lremovexattr, path, mapped.data()));
}

auto logic_compat::darwin::create_temporary_directory(char* path_template) noexcept -> char*
{
    if (!path_template)
    {
        darwin_errno = darwin_efault;
        return nullptr;
    }
    const i32 saved_errno = errno;
    auto* const result = ::mkdtemp(path_template);
    finish_io_call(saved_errno, !result);
    return result;
}

auto logic_compat::darwin::create_temporary_file(char* path_template, i32 suffix_length) noexcept
    -> i32
{
    if (!path_template)
    {
        darwin_errno = darwin_efault;
        return -1;
    }
    const std::string_view path(path_template);
    const auto suffix_size = static_cast<usize>(suffix_length);
    if (suffix_length < 0 || suffix_size >= path.size() ||
        path.find('/', path.size() - suffix_size) != std::string_view::npos)
    {
        darwin_errno = darwin_einval;
        return -1;
    }
    const i32 saved_errno = errno;
    const auto result = ::mkstemps(path_template, suffix_length);
    finish_io_call(saved_errno, result == -1);
    return result;
}

auto logic_compat::darwin::open_stream(const char* path, const char* mode) noexcept -> void*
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

auto logic_compat::darwin::close_stream(void* stream) noexcept -> i32
{
    static_assert(EOF == -1);
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->close();
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return EOF;
    }
    const i32 saved_errno = errno;
    const auto result = std::fclose(static_cast<std::FILE*>(stream));
    finish_io_call(saved_errno, result == EOF);
    return result;
}

auto logic_compat::darwin::stream_descriptor(void* stream) noexcept -> i32
{
    if (auto* file = StandardStream::lookup(stream))
    {
        const std::scoped_lock lock(file->mutex());
        return file->fd;
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return -1;
    }
    const i32 saved_errno = errno;
    const auto result = ::fileno(static_cast<std::FILE*>(stream));
    finish_io_call(saved_errno, result == -1);
    return result;
}

auto logic_compat::darwin::read_stream(void* buffer, usize size, usize count, void* stream) noexcept
    -> usize
{
    if (!valid_stream_transfer(buffer, size, count, stream))
    {
        return 0;
    }
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->read(buffer, size * count) / size;
    }
    auto* const file = static_cast<std::FILE*>(stream);
    const i32 saved_errno = errno;
    ::flockfile(file);
    errno = 0;
    const auto received = ::fread_unlocked(buffer, size, count, file);
    // Inspect the error indicator under the same lock as the read.
    const bool failed = received != count && errno != 0 && ::ferror_unlocked(file) != 0;
    finish_io_call(saved_errno, failed);
    ::funlockfile(file);
    return received;
}

auto logic_compat::darwin::write_stream(const void* data, usize size, usize count,
                                        void* stream) noexcept -> usize
{
    if (!valid_stream_transfer(data, size, count, stream))
    {
        return 0;
    }
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->write(data, size * count) / size;
    }
    const i32 saved_errno = errno;
    errno = 0;
    const auto written = std::fwrite(data, size, count, static_cast<std::FILE*>(stream));
    finish_io_call(saved_errno, written != count);
    return written;
}

auto logic_compat::darwin::put_character(i32 character, void* stream) noexcept -> i32
{
    if (auto* file = StandardStream::lookup(stream))
    {
        const auto byte = static_cast<u8>(character);
        return file->write(&byte, 1) == 1 ? byte : EOF;
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return EOF;
    }
    const auto saved_errno = errno;
    const auto result = std::fputc(character, static_cast<std::FILE*>(stream));
    finish_io_call(saved_errno, result == EOF);
    return result;
}

auto logic_compat::darwin::get_character(void* stream) noexcept -> i32
{
    u8 byte{};
    return read_stream(&byte, 1, 1, stream) == 1 ? byte : EOF;
}

auto logic_compat::darwin::unget_character(i32 character, void* stream) noexcept -> i32
{
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->put_back(character);
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return EOF;
    }
    const auto saved_errno = errno;
    errno = 0;
    const auto result = std::ungetc(character, static_cast<std::FILE*>(stream));
    finish_io_call(saved_errno, result == EOF && errno != 0);
    return result;
}

auto logic_compat::darwin::read_stream_line(char** line, usize* capacity, void* stream) noexcept
    -> i64
{
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->read_line(line, capacity);
    }
    if (!line || !capacity || !stream)
    {
        darwin_errno = darwin_einval;
        return -1;
    }
    const auto saved_errno = errno;
    errno = 0;
    const auto length = ::getline(line, capacity, static_cast<std::FILE*>(stream));
    finish_io_call(saved_errno, length < 0 && errno != 0);
    return length;
}

auto logic_compat::darwin::flush_stream(void* stream) noexcept -> i32
{
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->flush();
    }
    const auto status = stream ? 0 : flush_standard_streams();
    const auto saved_errno = errno;
    const auto result = std::fflush(static_cast<std::FILE*>(stream));
    finish_io_call(saved_errno, result == EOF);
    return result == 0 ? status : EOF;
}

void logic_compat::darwin::lock_stream(void* stream) noexcept
{
    if (auto* file = StandardStream::lookup(stream))
    {
        file->mutex().lock();
    }
    else if (stream)
    {
        ::flockfile(static_cast<std::FILE*>(stream));
    }
    else
    {
        darwin_errno = darwin_efault;
    }
}

void logic_compat::darwin::unlock_stream(void* stream) noexcept
{
    if (auto* file = StandardStream::lookup(stream))
    {
        file->mutex().unlock();
    }
    else if (stream)
    {
        ::funlockfile(static_cast<std::FILE*>(stream));
    }
    else
    {
        darwin_errno = darwin_efault;
    }
}

auto logic_compat::darwin::stream_eof(void* stream) noexcept -> i32
{
    if (auto* file = StandardStream::lookup(stream))
    {
        const std::scoped_lock lock(file->mutex());
        return (file->flags & StandardStream::end_of_file) != 0;
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return 0;
    }
    return std::feof(static_cast<std::FILE*>(stream)) != 0;
}

auto logic_compat::darwin::stream_error(void* stream) noexcept -> i32
{
    if (auto* file = StandardStream::lookup(stream))
    {
        const std::scoped_lock lock(file->mutex());
        return (file->flags & StandardStream::failed) != 0;
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return 0;
    }
    return std::ferror(static_cast<std::FILE*>(stream)) != 0;
}

void logic_compat::darwin::clear_stream_error(void* stream) noexcept
{
    if (auto* file = StandardStream::lookup(stream))
    {
        const std::scoped_lock lock(file->mutex());
        file->flags &= ~(StandardStream::failed | StandardStream::end_of_file);
        return;
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return;
    }
    std::clearerr(static_cast<std::FILE*>(stream));
}

auto logic_compat::darwin::seek_stream(void* stream, i64 offset, i32 origin) noexcept -> i32
{
    static_assert(SEEK_SET == 0 && SEEK_CUR == 1 && SEEK_END == 2);
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return -1;
    }
    if (origin < SEEK_SET || origin > SEEK_END)
    {
        darwin_errno = darwin_einval;
        return -1;
    }
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->seek(offset, origin);
    }
    const i32 saved_errno = errno;
    const auto status = std::fseek(static_cast<std::FILE*>(stream), offset, origin);
    finish_io_call(saved_errno, status != 0);
    return status == 0 ? 0 : -1;
}

auto logic_compat::darwin::tell_stream(void* stream) noexcept -> i64
{
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->tell();
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return -1;
    }
    const i32 saved_errno = errno;
    const auto offset = std::ftell(static_cast<std::FILE*>(stream));
    static_assert(std::is_same_v<decltype(offset), const i64>);
    finish_io_call(saved_errno, offset == -1);
    return offset;
}

void logic_compat::darwin::rewind_stream(void* stream) noexcept
{
    if (auto* file = StandardStream::lookup(stream))
    {
        const std::scoped_lock lock(file->mutex());
        (void)file->seek(0, SEEK_SET);
        clear_stream_error(file);
        return;
    }
    if (!stream)
    {
        darwin_errno = darwin_efault;
        return;
    }
    auto* const file = static_cast<std::FILE*>(stream);
    ::flockfile(file);
    const auto status = seek_stream(stream, 0, SEEK_SET);
    // Darwin clears the indicators even if the seek failed.
    ::clearerr_unlocked(file);
    ::funlockfile(file);
    (void)status;
}

auto logic_compat::darwin::scan_string(const char* input, const char* format, ...) noexcept -> i32
{
    static_assert(EOF == -1);
    if (!input || !format)
    {
        darwin_errno = darwin_efault;
        return EOF;
    }
    const i32 saved_errno = errno;
    errno = 0;
    std::va_list arguments;
    va_start(arguments, format);
    const auto assigned = std::vsscanf(input, format, arguments);
    va_end(arguments);
    // EOF and a conversion mismatch need not set errno.
    finish_io_call(saved_errno, errno != 0);
    return assigned;
}
