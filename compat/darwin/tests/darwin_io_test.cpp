// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/process.hpp>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

namespace
{

class Pipe
{
  public:
    Pipe()
    {
        EXPECT_EQ(::pipe2(descriptors_.data(), O_CLOEXEC | O_NONBLOCK), 0);
    }
    Pipe(const Pipe&) = delete;
    Pipe& operator=(const Pipe&) = delete;
    ~Pipe()
    {
        ::close(descriptors_[0]);
        ::close(descriptors_[1]);
    }

    int reader() const
    {
        return descriptors_[0];
    }
    int writer() const
    {
        return descriptors_[1];
    }

  private:
    std::array<int, 2> descriptors_{-1, -1};
};

constexpr int darwin_ebadf = 9;
constexpr int darwin_eagain = 35;

TEST(DarwinWrite, DeliversBytesAndLeavesTheGuestErrorAlone)
{
    Pipe pipe;
    constexpr std::string_view payload = "maccompat write\n";
    *logic_compat_darwin_error() = 123;
    ASSERT_EQ(logic_compat_darwin_write(pipe.writer(), payload.data(), payload.size()),
              static_cast<std::int64_t>(payload.size()));
    EXPECT_EQ(*logic_compat_darwin_error(), 123);
    std::array<char, 32> received{};
    ASSERT_EQ(::read(pipe.reader(), received.data(), received.size()),
              static_cast<ssize_t>(payload.size()));
    EXPECT_EQ(std::string_view(received.data(), payload.size()), payload);
    *logic_compat_darwin_error() = 0;
}

TEST(DarwinWrite, ReportsDarwinErrorNumbersWithoutTouchingHostErrno)
{
    errno = EINVAL;
    EXPECT_EQ(logic_compat_darwin_write(-1, nullptr, 0), -1);
    EXPECT_EQ(errno, EINVAL);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_ebadf);

    // EAGAIN is 11 on Linux and 35 on Darwin.
    Pipe full;
    const int capacity = ::fcntl(full.writer(), F_GETPIPE_SZ);
    ASSERT_GT(capacity, 0);
    const std::vector<char> padding(static_cast<std::size_t>(capacity));
    ASSERT_EQ(::write(full.writer(), padding.data(), padding.size()), capacity);
    errno = 0;
    EXPECT_EQ(logic_compat_darwin_write(full.writer(), "x", 1), -1);
    EXPECT_EQ(errno, 0);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_eagain);
    *logic_compat_darwin_error() = 0;
}

TEST(DarwinWrite, KeepsOneErrorSlotPerThread)
{
    *logic_compat_darwin_error() = 77;
    int other = -1;
    int* const main_slot = logic_compat_darwin_error();
    {
        std::jthread worker(
            [&]
            {
                int* const other_slot = logic_compat_darwin_error();
                EXPECT_NE(other_slot, main_slot);
                other = *other_slot;
                EXPECT_EQ(logic_compat_darwin_write(-1, nullptr, 0), -1);
            });
    }
    EXPECT_EQ(other, 0);
    EXPECT_EQ(*logic_compat_darwin_error(), 77);
    *logic_compat_darwin_error() = 0;
}

TEST(DarwinClose, ReportsBadDescriptorWithoutTouchingHostErrno)
{
    *logic_compat_darwin_error() = 123;
    errno = EINVAL;
    const int result = logic_compat::darwin::close_descriptor(-1);
    const int host_errno = errno;
    EXPECT_EQ(result, -1);
    EXPECT_EQ(host_errno, EINVAL);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_ebadf);
    *logic_compat_darwin_error() = 0;
}

TEST(DarwinStreamClose, TranslatesFlushErrorAndStillClosesDescriptor)
{
    Pipe pipe;
    const int capacity = ::fcntl(pipe.writer(), F_GETPIPE_SZ);
    ASSERT_GT(capacity, 0);
    const std::vector<char> padding(static_cast<std::size_t>(capacity));
    ASSERT_EQ(::write(pipe.writer(), padding.data(), padding.size()), capacity);

    const int descriptor = ::dup(pipe.writer());
    ASSERT_GE(descriptor, 0);
    auto* const stream = ::fdopen(descriptor, "w");
    if (!stream)
    {
        ::close(descriptor);
    }
    ASSERT_NE(stream, nullptr);
    const auto written = logic_compat::darwin::write_stream("x", 1, 1, stream);
    *logic_compat_darwin_error() = 123;
    errno = EINVAL;
    const int result = logic_compat::darwin::close_stream(stream);
    const int host_error = errno;
    const int guest_error = *logic_compat_darwin_error();
    *logic_compat_darwin_error() = 0;
    EXPECT_EQ(written, 1U);
    EXPECT_EQ(result, EOF);
    EXPECT_EQ(host_error, EINVAL);
    EXPECT_EQ(guest_error, darwin_eagain);
    EXPECT_EQ(::fcntl(descriptor, F_GETFD), -1);
    EXPECT_EQ(errno, EBADF);
}

TEST(DarwinStandardErrorDeathTest, CountsWholeElementsAndKeepsErrorAfterPartialWrite)
{
    using namespace logic_compat::darwin;
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    Pipe pipe;
    const int capacity = ::fcntl(pipe.writer(), F_GETPIPE_SZ);
    ASSERT_GT(capacity, 2);

    // An empty pipe fits one whole element and all but two bytes of the second.
    const auto element_size = static_cast<std::size_t>(capacity) / 2 + 1;
    std::string payload(2 * element_size, 'a');
    payload[element_size] = 'b';
    std::string received(static_cast<std::size_t>(capacity), '\0');
    ASSERT_EXIT(
        {
            if (::dup2(pipe.writer(), STDERR_FILENO) == -1)
            {
                std::_Exit(1);
            }
            auto* const stream = standard_error_pointer;
            *logic_compat_darwin_error() = 0;
            if (stream_error(stream) != 0 ||
                write_stream(payload.data(), element_size, 2, stream) != 1)
            {
                std::_Exit(2);
            }
            if (*logic_compat_darwin_error() != darwin_eagain || stream_error(stream) == 0)
            {
                std::_Exit(3);
            }
            if (::read(pipe.reader(), received.data(), received.size()) != capacity ||
                !payload.starts_with(received))
            {
                std::_Exit(4);
            }
            char retry_byte{};
            if (write_stream("x", 1, 1, stream) != 1 || stream_error(stream) == 0 ||
                ::read(pipe.reader(), &retry_byte, 1) != 1 || retry_byte != 'x')
            {
                std::_Exit(5);
            }
            std::_Exit(0);
        },
        ::testing::ExitedWithCode(0), "");
}

TEST(DarwinStreamRead, TranslatesPipeErrorsAndRewindClearsTheStreamError)
{
    Pipe pipe;
    const auto fd = ::dup(pipe.reader());
    ASSERT_GE(fd, 0);
    auto* const stream = ::fdopen(fd, "r");
    if (!stream)
    {
        ::close(fd);
    }
    ASSERT_NE(stream, nullptr);

    errno = ERANGE;
    char byte{};
    EXPECT_EQ(logic_compat::darwin::read_stream(&byte, 1, 1, stream), 0U);
    EXPECT_EQ(errno, ERANGE);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_eagain);
    EXPECT_NE(std::ferror(stream), 0);

    errno = ERANGE;
    logic_compat::darwin::rewind_stream(stream);
    EXPECT_EQ(errno, ERANGE);
    EXPECT_EQ(*logic_compat_darwin_error(), 29);
    EXPECT_EQ(std::ferror(stream), 0);

    EXPECT_EQ(logic_compat::darwin::tell_stream(stream), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 29);
    EXPECT_EQ(logic_compat::darwin::seek_stream(stream, 0, SEEK_SET), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), 29);
    EXPECT_EQ(logic_compat::darwin::close_stream(stream), 0);
    *logic_compat_darwin_error() = 0;
}

TEST(DarwinScan, DistinguishesEndOfInputFromInvalidPointers)
{
    i32 output = 42;
    *logic_compat_darwin_error() = 123;
    errno = ERANGE;
    const auto eof = logic_compat::darwin::scan_string("", "%d", &output);
    const auto guest_eof_errno = *logic_compat_darwin_error();
    const auto host_eof_errno = errno;
    errno = ERANGE;
    const auto invalid = logic_compat::darwin::scan_string(nullptr, "%d", &output);
    const auto guest_invalid_errno = *logic_compat_darwin_error();
    const auto host_invalid_errno = errno;
    *logic_compat_darwin_error() = 0;

    EXPECT_EQ(eof, EOF);
    EXPECT_EQ(guest_eof_errno, 123);
    EXPECT_EQ(host_eof_errno, ERANGE);
    EXPECT_EQ(invalid, EOF);
    EXPECT_EQ(guest_invalid_errno, 14);
    EXPECT_EQ(host_invalid_errno, ERANGE);
    EXPECT_EQ(output, 42);
}

TEST(DarwinProcess, GetpidIsTheHostProcess)
{
    EXPECT_EQ(logic_compat_darwin_getpid(), ::getpid());
}

} // namespace
