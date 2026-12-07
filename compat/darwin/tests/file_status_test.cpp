// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/file_status.hpp>
#include <logic_compat/darwin/io.hpp>

#include "../file_status.hpp"

#include <array>
#include <cerrno>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
using namespace logic_compat::darwin;
using Record = std::array<u8, 144>;

template <typename T> auto field(const Record& record, usize offset) -> T
{
    T value;
    std::memcpy(&value, record.data() + offset, sizeof(value));
    return value;
}

TEST(FileStatus, WireWidthsAndMaximumRepresentableValues)
{
    struct statx host{};
    host.stx_mask = STATX_BASIC_STATS | STATX_BTIME;
    host.stx_dev_major = 0xfff;
    host.stx_dev_minor = 0xffffe;
    host.stx_rdev_major = 0x781;
    host.stx_rdev_minor = 0x65432;
    host.stx_mode = S_IFCHR | 07654;
    host.stx_nlink = 65536;
    host.stx_ino = std::numeric_limits<u64>::max();
    host.stx_uid = 0xabcdef01;
    host.stx_gid = 0xcdef0123;
    host.stx_atime = {-1, 123, 0};
    host.stx_mtime = {-2, 234, 0};
    host.stx_ctime = {0x100000001, 345, 0};
    host.stx_btime = {-3, 456, 0};
    host.stx_size = host.stx_blocks = std::numeric_limits<i64>::max();
    host.stx_blksize = std::numeric_limits<i32>::max();
    host.stx_attributes =
        STATX_ATTR_APPEND | STATX_ATTR_NODUMP | STATX_ATTR_IMMUTABLE | STATX_ATTR_VERITY;
    host.stx_attributes_mask = STATX_ATTR_APPEND | STATX_ATTR_NODUMP | STATX_ATTR_VERITY;

    Record record;
    record.fill(0xa5);
    ASSERT_EQ(copy_file_status(host, record.data()), 0);
    EXPECT_EQ(field<u32>(record, 0), 0xfffffffeu);
    EXPECT_EQ(field<u16>(record, 4), 0027654);
    EXPECT_EQ(field<u16>(record, 6), 65535);
    EXPECT_EQ(field<u64>(record, 8), host.stx_ino);
    EXPECT_EQ(field<u32>(record, 16), host.stx_uid);
    EXPECT_EQ(field<u32>(record, 20), host.stx_gid);
    EXPECT_EQ(field<u32>(record, 24), 0x81765432u);
    EXPECT_EQ(field<u32>(record, 28), 0u);
    EXPECT_EQ(field<i64>(record, 32), -1);
    EXPECT_EQ(field<i64>(record, 40), 123);
    EXPECT_EQ(field<i64>(record, 48), -2);
    EXPECT_EQ(field<i64>(record, 56), 234);
    EXPECT_EQ(field<i64>(record, 64), 0x100000001);
    EXPECT_EQ(field<i64>(record, 72), 345);
    EXPECT_EQ(field<i64>(record, 80), -3);
    EXPECT_EQ(field<i64>(record, 88), 456);
    EXPECT_EQ(field<i64>(record, 96), std::numeric_limits<i64>::max());
    EXPECT_EQ(field<i64>(record, 104), std::numeric_limits<i64>::max());
    EXPECT_EQ(field<i32>(record, 112), std::numeric_limits<i32>::max());
    EXPECT_EQ(field<u32>(record, 116), 0x40001u);
    for (usize offset = 120; offset < record.size(); ++offset)
    {
        EXPECT_EQ(record[offset], 0);
    }

    host.stx_mask &= ~(STATX_BTIME | STATX_NLINK);
    host.stx_attributes_mask = STATX_ATTR_IMMUTABLE;
    ASSERT_EQ(copy_file_status(host, record.data()), 0);
    EXPECT_EQ(field<u16>(record, 6), 1);
    EXPECT_EQ(field<i64>(record, 80), 0);
    EXPECT_EQ(field<i64>(record, 88), 0);
    EXPECT_EQ(field<u32>(record, 116), 0x20000u);
    host.stx_mode = S_IFREG | 0644;
    ASSERT_EQ(copy_file_status(host, record.data()), 0);
    EXPECT_EQ(field<i32>(record, 24), 0);
}

TEST(FileStatus, FilesystemDeviceIdentityIsReversible)
{
    struct statx host{};
    host.stx_mask = STATX_BASIC_STATS;
    host.stx_mode = S_IFREG;
    Record output{};
    for (const u32 major : {0u, 3u, 252u, 255u, 256u, 259u, 0x203u, 0x403u, 0x803u, 0xffeu, 0xfffu})
    {
        for (const u32 minor : {0u, 1u, 255u, 256u, 0x80000u, 0xffffeu, 0xfffffu})
        {
            if (major == 0xfff && minor == 0xfffff)
            {
                continue; // NODEV is checked below.
            }
            host.stx_dev_major = major;
            host.stx_dev_minor = minor;
            ASSERT_EQ(copy_file_status(host, output.data()), 0);
            const u32 word = field<u32>(output, 0);
            const u32 guest_major = word >> 24;
            const u32 guest_minor = word & 0xffffff;
            EXPECT_EQ(((guest_minor >> 20) << 8) | guest_major, major);
            EXPECT_EQ(guest_minor & 0xfffff, minor);
            EXPECT_EQ(field<u32>(output, 24), 0u);
        }
    }
}

TEST(FileStatus, ErrorsBeforeCopyLeaveOutputAlone)
{
    struct statx valid{};
    valid.stx_mask = STATX_BASIC_STATS;
    valid.stx_mode = S_IFCHR;
    Record initial;
    initial.fill(0x5a);
    Record output = initial;
    for (auto member : {&statx::stx_dev_major, &statx::stx_rdev_major, &statx::stx_dev_minor,
                        &statx::stx_rdev_minor, &statx::stx_blksize})
    {
        auto host = valid;
        host.*member = std::numeric_limits<u32>::max();
        EXPECT_EQ(copy_file_status(host, output.data()), EOVERFLOW);
        EXPECT_EQ(output, initial);
    }
    for (auto member : {&statx::stx_size, &statx::stx_blocks})
    {
        auto host = valid;
        host.*member = u64{1} << 63;
        EXPECT_EQ(copy_file_status(host, output.data()), EOVERFLOW);
        EXPECT_EQ(output, initial);
    }
    for (const auto& [major, minor] :
         {std::pair{4096u, 0u}, std::pair{0u, 0x100000u}, std::pair{4095u, 0xfffffu}})
    {
        auto host = valid;
        host.stx_dev_major = major;
        host.stx_dev_minor = minor;
        EXPECT_EQ(copy_file_status(host, output.data()), EOVERFLOW);
        EXPECT_EQ(output, initial);
        host = valid;
        host.stx_rdev_major = major;
        host.stx_rdev_minor = minor;
        EXPECT_EQ(copy_file_status(host, output.data()), EOVERFLOW);
        EXPECT_EQ(output, initial);
    }
    valid.stx_mask &= ~STATX_MODE;
    EXPECT_EQ(copy_file_status(valid, output.data()), EOPNOTSUPP);
    EXPECT_EQ(output, initial);
    valid.stx_mask |= STATX_MODE;
    valid.stx_mode = 0600;
    EXPECT_EQ(copy_file_status(valid, output.data()), EBADF);
    EXPECT_EQ(output, initial);
}

TEST(FileStatus, UsesLegacyAtimeWhenHostMarksItAsADummy)
{
    struct statx host{};
    host.stx_mask = STATX_BASIC_STATS & ~STATX_ATIME;
    host.stx_mode = S_IFREG;
    host.stx_atime = {101, 123456789, 0};
    Record output{};
    ASSERT_EQ(copy_file_status(host, output.data()), 0);
    EXPECT_EQ(field<i64>(output, 32), 101);
    EXPECT_EQ(field<i64>(output, 40), 123456789);
}

TEST(FileStatus, HostAndGuestErrnoAndLiveBirthTime)
{
    constexpr auto path = "/dev/null";
    struct statx native{};
    ASSERT_EQ(::statx(AT_FDCWD, path, 0, STATX_BASIC_STATS | STATX_BTIME, &native), 0);
    Record record{};
    *logic_compat_darwin_error() = 123;
    errno = EINVAL;
    const auto status = file_status(path, record.data());
    const auto success_errno = errno;
    ASSERT_EQ(status, 0);
    EXPECT_EQ(success_errno, EINVAL);
    EXPECT_EQ(*logic_compat_darwin_error(), 123);
    EXPECT_EQ(field<i64>(record, 80), native.stx_mask & STATX_BTIME ? native.stx_btime.tv_sec : 0);
    EXPECT_EQ(field<i64>(record, 88), native.stx_mask & STATX_BTIME ? native.stx_btime.tv_nsec : 0);

    errno = ERANGE;
    const auto failure = descriptor_status(AT_FDCWD, record.data());
    const auto failure_errno = errno;
    EXPECT_EQ(failure, -1);
    EXPECT_EQ(failure_errno, ERANGE);
    EXPECT_EQ(*logic_compat_darwin_error(), 9);
}

TEST(FileStatus, ReadsTheNextPathPageOnlyWhenNeeded)
{
    const auto page = static_cast<usize>(getpagesize());
    char* const start = static_cast<char*>(
        mmap(nullptr, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    ASSERT_NE(start, MAP_FAILED);
    const auto unmap = [page](char* base)
    {
        munmap(base, 2 * page);
    };
    const std::unique_ptr<char, decltype(unmap)> mapping(start, unmap);
    constexpr char path[] = "/dev/null";
    char* const boundary = start + page;
    ASSERT_EQ(mprotect(boundary, page, PROT_READ), 0);
    Record record{};
    std::memcpy(boundary - sizeof(path), path, sizeof(path));
    unsigned char resident = 0;
    ASSERT_EQ(mincore(boundary, page, &resident), 0);
    ASSERT_EQ(resident & 1, 0);
    ASSERT_EQ(file_status(boundary - sizeof(path), record.data()), 0);
    ASSERT_EQ(mincore(boundary, page, &resident), 0);
    EXPECT_EQ(resident & 1, 0);

    ASSERT_EQ(mprotect(boundary, page, PROT_READ | PROT_WRITE), 0);
    std::memcpy(boundary - 1, path, sizeof(path));
    EXPECT_EQ(link_status(boundary - 1, record.data()), 0);
}
} // namespace
