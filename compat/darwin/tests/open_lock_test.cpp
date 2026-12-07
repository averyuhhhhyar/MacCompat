// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include <array>
#include <barrier>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <string>
#include <thread>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace
{
using logic_compat::darwin::open_path;

constexpr int shared = 0x10;
constexpr int exclusive = 0x20;
constexpr int nonblock = 0x4;
constexpr int append = 0x8;
constexpr int truncate_file = 0x400;
constexpr int create = 0x200;
constexpr int cloexec = 0x1000000;

class LockedOpen : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        ASSERT_NE(::mkdtemp(directory.data()), nullptr);
        path = directory + "/target";
        fd = ::open(path.c_str(), O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
        ASSERT_GE(fd, 0);
        ASSERT_EQ(::write(fd, "data", 4), 4);
    }

    void TearDown() override
    {
        if (fd >= 0)
        {
            ::close(fd);
        }
        if (!path.empty())
        {
            ::unlink(path.c_str());
            ::unlink((path + ".link").c_str());
            ::rmdir(directory.c_str());
        }
    }

    std::string directory = (std::filesystem::temp_directory_path() / "open-lock-XXXXXX").string();
    std::string path;
    int fd = -1;
};

TEST_F(LockedOpen, SharedLocksSurviveDuplicateUntilLastClose)
{
    *logic_compat_darwin_error() = 123;
    errno = EDOM;
    const int first = open_path(path.c_str(), shared | cloexec);
    const int saved_errno = errno;
    ASSERT_GE(first, 0);
    EXPECT_EQ(saved_errno, EDOM);
    EXPECT_EQ(*logic_compat_darwin_error(), 123);
    EXPECT_EQ(::fcntl(first, F_GETFD), FD_CLOEXEC);
    EXPECT_EQ(::fcntl(first, F_GETFL) & O_NONBLOCK, 0);
    const int duplicate = ::dup(first);
    ASSERT_GE(duplicate, 0);
    EXPECT_EQ(::close(first), 0);
    ASSERT_EQ(::flock(fd, LOCK_SH | LOCK_NB), 0);
    ASSERT_EQ(::flock(fd, LOCK_UN), 0);
    EXPECT_EQ(::flock(fd, LOCK_EX | LOCK_NB), -1);
    EXPECT_EQ(errno, EWOULDBLOCK);
    ASSERT_EQ(::close(duplicate), 0);
    EXPECT_EQ(::flock(fd, LOCK_EX | LOCK_NB), 0);
}

TEST_F(LockedOpen, ConflictPreservesDataAndErrnoAndDoesNotLeakDescriptors)
{
    ASSERT_EQ(::flock(fd, LOCK_SH), 0);
    const auto count_fds = []
    {
        return std::distance(std::filesystem::directory_iterator("/proc/self/fd"),
                             std::filesystem::directory_iterator{});
    };
    const auto before = count_fds();
    for (int access : {O_RDONLY, O_WRONLY, O_RDWR})
    {
        errno = ERANGE;
        const auto result =
            open_path(path.c_str(), access | shared | exclusive | truncate_file | nonblock);
        const int host_errno = errno;
        EXPECT_EQ(result, -1);
        EXPECT_EQ(host_errno, ERANGE);
        EXPECT_EQ(*logic_compat_darwin_error(), 35);
    }
    EXPECT_EQ(count_fds(), before);
    std::array<char, 4> data{};
    ASSERT_EQ(::pread(fd, data.data(), data.size(), 0), 4);
    EXPECT_EQ(std::string(data.data(), data.size()), "data");
    ASSERT_EQ(::flock(fd, LOCK_UN), 0);

    const int writer = open_path(
        path.c_str(), O_WRONLY | exclusive | create | truncate_file | nonblock | append | cloexec,
        0644);
    ASSERT_GE(writer, 0);
    EXPECT_EQ(::fcntl(writer, F_GETFL) & (O_ACCMODE | O_NONBLOCK | O_APPEND | O_NOATIME),
              O_WRONLY | O_NONBLOCK | O_APPEND);
    EXPECT_EQ(::fcntl(writer, F_GETFD), FD_CLOEXEC);
    EXPECT_EQ(::pread(fd, data.data(), data.size(), 0), 0);
    EXPECT_EQ(::close(writer), 0);
}

TEST_F(LockedOpen, TruncationDoesNotUpgradeReadOnlyDescriptor)
{
    const int reader = open_path(path.c_str(), truncate_file | exclusive);
    ASSERT_GE(reader, 0);
    EXPECT_EQ(::fcntl(reader, F_GETFL) & O_ACCMODE, O_RDONLY);
    EXPECT_EQ(::write(reader, "!", 1), -1);
    EXPECT_EQ(errno, EBADF);
    EXPECT_EQ(::lseek(fd, 0, SEEK_END), 0);
    EXPECT_EQ(::close(reader), 0);
}

TEST_F(LockedOpen, LinuxMappingRetainsTheLockedDescription)
{
    const int reader = open_path(path.c_str(), shared);
    ASSERT_GE(reader, 0);
    void* mapping = ::mmap(nullptr, 4, PROT_READ, MAP_PRIVATE, reader, 0);
    ASSERT_NE(mapping, MAP_FAILED);
    ASSERT_EQ(::close(reader), 0);
    EXPECT_EQ(::flock(fd, LOCK_EX | LOCK_NB), -1);
    EXPECT_EQ(errno, EWOULDBLOCK);
    ASSERT_EQ(::munmap(mapping, 4), 0);
    EXPECT_EQ(::flock(fd, LOCK_EX | LOCK_NB), 0);
}

TEST(LockedOpenFailure, TruncateErrorReleasesTheAcquiredLock)
{
    const int fd = ::memfd_create("open-lock", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    ASSERT_GE(fd, 0);
    ASSERT_EQ(::write(fd, "data", 4), 4);
    ASSERT_EQ(::fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK), 0);
    const auto path = "/proc/self/fd/" + std::to_string(fd);
    errno = EDOM;
    const int result = open_path(path.c_str(), O_RDWR | exclusive | truncate_file);
    const int host_errno = errno;
    EXPECT_EQ(result, -1);
    EXPECT_EQ(host_errno, EDOM);
    EXPECT_EQ(*logic_compat_darwin_error(), 1);
    EXPECT_EQ(::lseek(fd, 0, SEEK_END), 4);
    EXPECT_EQ(::flock(fd, LOCK_EX | LOCK_NB), 0);
    EXPECT_EQ(::close(fd), 0);
}

TEST(LockedOpenFailure, CreateOnPinnedFileRequiresFilesystemOwnership)
{
    const int pin = ::open("/proc/version", O_PATH | O_CLOEXEC);
    ASSERT_GE(pin, 0);
    struct stat status{};
    ASSERT_EQ(::fstat(pin, &status), 0);
    const auto name = "/proc/self/fd/" + std::to_string(pin);
    const int reader = open_path(name.c_str(), shared | nonblock);
    ASSERT_GE(reader, 0);
    EXPECT_EQ(::close(reader), 0);
    const int created = open_path(name.c_str(), shared | nonblock | create, 0600);
    if (status.st_uid == ::geteuid())
    {
        EXPECT_GE(created, 0);
        EXPECT_EQ(::close(created), 0);
    }
    else
    {
        EXPECT_EQ(created, -1);
        EXPECT_EQ(*logic_compat_darwin_error(), 13);
    }
    EXPECT_EQ(::close(pin), 0);
}

TEST_F(LockedOpen, NonexclusiveCreateCanReturnAReadOnlyLockedDescriptor)
{
    ASSERT_EQ(::unlink(path.c_str()), 0);
    const int reader = open_path(path.c_str(), shared | create | truncate_file, 0400);
    ASSERT_GE(reader, 0);
    struct stat status{};
    EXPECT_EQ(::fstat(reader, &status), 0);
    EXPECT_EQ(status.st_mode & 0222, 0u);
    EXPECT_EQ(::fcntl(reader, F_GETFL) & O_ACCMODE, O_RDONLY);
    EXPECT_EQ(open_path(path.c_str(), exclusive | nonblock), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 35);
    EXPECT_EQ(::close(reader), 0);
}

TEST_F(LockedOpen, NonexclusiveCreateRacingUnlinkDoesNotReportAMissingFile)
{
    std::barrier start{2};
    std::jthread peer(
        [&]
        {
            start.arrive_and_wait();
            for (int i = 0; i < 512; ++i)
            {
                const int opened = ::open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
                ASSERT_GE(opened, 0);
                EXPECT_EQ(::unlink(path.c_str()), 0);
                EXPECT_EQ(::close(opened), 0);
            }
        });
    start.arrive_and_wait();
    for (int i = 0; i < 512; ++i)
    {
        const int opened = open_path(path.c_str(), O_WRONLY | create | exclusive, 0600);
        if (opened < 0)
        {
            ASSERT_EQ(*logic_compat_darwin_error(), 35); // bounded retry under continuing churn
        }
        else
        {
            EXPECT_EQ(::close(opened), 0);
        }
    }
}

TEST_F(LockedOpen, ExistingSymlinkRespectsNoFollow)
{
    const auto link = path + ".link";
    ASSERT_EQ(::symlink(path.c_str(), link.c_str()), 0);
    EXPECT_EQ(open_path(link.c_str(), shared | 0x100), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 62);
    const int reader = open_path(link.c_str(), shared | create, 0600);
    ASSERT_GE(reader, 0);
    EXPECT_EQ(::flock(fd, LOCK_EX | LOCK_NB), -1);
    EXPECT_EQ(errno, EWOULDBLOCK);
    EXPECT_EQ(::close(reader), 0);
    ASSERT_EQ(::unlink(path.c_str()), 0);
    EXPECT_EQ(open_path(link.c_str(), shared | create, 0600), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 2);
    EXPECT_EQ(::unlink(link.c_str()), 0);
}

TEST_F(LockedOpen, FailedCreateAndUnsupportedCombinationsPreserveThePath)
{
    ASSERT_EQ(open_path(path.c_str(), O_WRONLY | exclusive | create | 0x800 | truncate_file, 0600),
              -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 17);
    for (int invalid : {0x200000, 0x8000, 3})
    {
        EXPECT_EQ(open_path(path.c_str(), shared | invalid), -1);
        EXPECT_EQ(*logic_compat_darwin_error(), 22);
    }
    ASSERT_EQ(::lseek(fd, 0, SEEK_END), 4);
    ASSERT_EQ(::unlink(path.c_str()), 0);
    EXPECT_EQ(open_path(path.c_str(), shared), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 2);
    ASSERT_EQ(::mkfifo(path.c_str(), 0600), 0);
    EXPECT_EQ(open_path(path.c_str(), shared), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 45);
    const int observer = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
    ASSERT_GE(observer, 0);
    EXPECT_EQ(open_path(path.c_str(), O_WRONLY | exclusive), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 45);
    // A transient writer open and close would leave POLLHUP on the reader.
    ::pollfd watched{observer, POLLIN, 0};
    EXPECT_EQ(::poll(&watched, 1, 0), 0);
    EXPECT_EQ(::close(observer), 0);
}
} // namespace
