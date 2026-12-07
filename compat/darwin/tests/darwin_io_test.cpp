// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/process.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <latch>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <poll.h>
#include <pty.h>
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

TEST(DarwinStandardStreamsDeathTest, RetainsPendingBytesAcrossNonblockingFlushFailure)
{
    using namespace logic_compat::darwin;
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    Pipe pipe;
    const int capacity = ::fcntl(pipe.writer(), F_GETPIPE_SZ);
    ASSERT_GT(capacity, 0);
    std::string filling(static_cast<usize>(capacity), 'p');
    ASSERT_EXIT(
        {
            auto* out = standard_output_pointer;
            if (::dup2(pipe.writer(), STDOUT_FILENO) < 0 ||
                ::write(pipe.writer(), filling.data(), filling.size()) != capacity ||
                write_stream("head", 1, 4, out) != 4)
            {
                std::_Exit(1);
            }
            errno = ERANGE;
            if (flush_stream(out) != EOF || *logic_compat_darwin_error() != darwin_eagain ||
                errno != ERANGE || !stream_error(out) || stream_eof(out))
            {
                std::_Exit(2);
            }
            if (::read(pipe.reader(), filling.data(), filling.size()) != capacity ||
                put_character('!', out) != '!' || flush_stream(out) || !stream_error(out))
            {
                std::_Exit(3);
            }
            clear_stream_error(out);
            char received[6]{};
            std::_Exit(!stream_error(out) &&
                               ::read(pipe.reader(), received, sizeof(received)) == 5 &&
                               std::string_view(received) == "head!"
                           ? 0
                           : 4);
        },
        ::testing::ExitedWithCode(0), "");
}

TEST(DarwinStandardStreamsDeathTest, DistinguishesWouldBlockFromEofAndKeepsUnreadPipeBytes)
{
    using namespace logic_compat::darwin;
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    Pipe pipe;
    ASSERT_EXIT(
        {
            auto* in = standard_input_pointer;
            if (::dup2(pipe.reader(), STDIN_FILENO) < 0 || get_character(in) != EOF ||
                !stream_error(in) || stream_eof(in) ||
                *logic_compat_darwin_error() != darwin_eagain)
            {
                std::_Exit(1);
            }
            clear_stream_error(in);
            std::string text(3072, 'q');
            text[1500] = '\0';
            text.back() = '\n';
            if (::write(pipe.writer(), text.data(), text.size()) !=
                    static_cast<ssize_t>(text.size()) ||
                ::close(pipe.writer()) || get_character(in) != 'q' || flush_stream(in) ||
                unget_character('Q', in) != 'Q')
            {
                std::_Exit(2);
            }
            char* line = nullptr;
            usize size = 123; // ignored with a null line pointer
            text.front() = 'Q';
            const auto length = read_stream_line(&line, &size, in);
            if (length != static_cast<i64>(text.size()) || size <= text.size() ||
                std::string_view(line, text.size()) != text || line[length] != '\0')
            {
                std::_Exit(3);
            }
            std::free(line);
            *logic_compat_darwin_error() = 123;
            std::_Exit(get_character(in) == EOF && stream_eof(in) && !stream_error(in) &&
                               *logic_compat_darwin_error() == 123
                           ? 0
                           : 4);
        },
        ::testing::ExitedWithCode(0), "");
}

TEST(DarwinStandardStreams, RecursiveLockKeepsPushbackAndReadTogether)
{
    using namespace logic_compat::darwin;
    std::barrier start(2);
    std::atomic<bool> matched = true;
    auto round_trip = [&](int byte)
    {
        auto* stream = standard_input_pointer;
        start.arrive_and_wait();
        for (int i = 0; i < 256; ++i)
        {
            lock_stream(stream);
            lock_stream(stream);
            const auto pushed = unget_character(byte, stream);
            unlock_stream(stream);
            std::this_thread::yield();
            if (pushed != byte || get_character(stream) != byte)
            {
                matched = false;
            }
            unlock_stream(stream);
        }
    };
    std::jthread worker(round_trip, 'x');
    round_trip('y');
    worker.join();
    EXPECT_TRUE(matched.load());
}

auto fill_terminal(int slave) -> usize
{
    const auto flags = ::fcntl(slave, F_GETFL);
    if (flags < 0 || ::fcntl(slave, F_SETFL, flags | O_NONBLOCK) < 0)
    {
        return 0;
    }
    std::array<char, 1024> padding{};
    usize queued = 0;
    for (const auto chunk : {padding.size(), usize{1}})
    {
        ssize_t sent{};
        while ((sent = ::write(slave, padding.data(), chunk)) > 0)
        {
            queued += static_cast<usize>(sent);
        }
        if (sent != -1 || errno != EAGAIN)
        {
            return 0;
        }
    }
    return ::fcntl(slave, F_SETFL, flags) == 0 ? queued : 0;
}

bool wait_for_blocked_reader(pid_t tid)
{
    const auto path = "/proc/self/task/" + std::to_string(tid) + "/status";
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline)
    {
        std::ifstream status(path);
        std::string line;
        while (std::getline(status, line))
        {
            if (line.starts_with("State:\tS"))
            {
                return true;
            }
        }
        std::this_thread::yield();
    }
    return false;
}

TEST(DarwinStandardStreamsDeathTest, FlushesTerminalOutputOnNewlineAndBeforeTerminalRead)
{
    using namespace logic_compat::darwin;
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(
        {
            int master = -1;
            int slave = -1;
            ::alarm(10);
            termios mode{};
            if (::openpty(&master, &slave, nullptr, nullptr, nullptr) ||
                ::fcntl(master, F_SETFL, O_NONBLOCK) < 0 || ::tcgetattr(slave, &mode))
            {
                std::_Exit(1);
            }
            ::cfmakeraw(&mode);
            if (::tcsetattr(slave, TCSANOW, &mode) || ::dup2(slave, STDOUT_FILENO) < 0 ||
                ::dup2(slave, STDIN_FILENO) < 0)
            {
                std::_Exit(2);
            }
            auto* out = standard_output_pointer;
            pollfd available{};
            available.fd = master;
            available.events = POLLIN;
            char bytes[8]{};
            if (put_character('?', out) != '?' || ::read(master, bytes, sizeof(bytes)) != -1 ||
                errno != EAGAIN || put_character('\n', out) != '\n' ||
                ::poll(&available, 1, 1000) != 1 || ::read(master, bytes, sizeof(bytes)) != 2 ||
                std::string_view(bytes, 2) != "?\n")
            {
                std::_Exit(3);
            }
            if (put_character('!', out) != '!')
            {
                std::_Exit(4);
            }
            int input = EOF;
            std::jthread reader(
                [&]
                {
                    input = get_character(standard_input_pointer);
                });
            if (::poll(&available, 1, 2000) != 1 || ::read(master, bytes, sizeof(bytes)) != 1 ||
                bytes[0] != '!' || ::write(master, "x", 1) != 1)
            {
                std::_Exit(5);
            }
            reader.join();
            if (input != 'x')
            {
                std::_Exit(6);
            }

            // The writer will only drain the output queue after its last unlock returns.
            auto queued = fill_terminal(slave);
            lock_stream(out);
            lock_stream(out);
            if (!queued || put_character('>', out) != '>')
            {
                std::_Exit(7);
            }
            std::latch started(1);
            pid_t reader_tid{};
            std::jthread contender(
                [&]
                {
                    lock_stream(standard_input_pointer);
                    reader_tid = ::gettid();
                    started.count_down();
                    input = get_character(standard_input_pointer);
                    unlock_stream(standard_input_pointer);
                });
            started.wait();
            // After signaling, the contender only refills stdin. Hold stdout until it blocks.
            if (!wait_for_blocked_reader(reader_tid))
            {
                std::_Exit(12);
            }
            unlock_stream(out);
            unlock_stream(out);
            char padding[1024];
            while (queued)
            {
                if (::poll(&available, 1, 2000) != 1)
                {
                    std::_Exit(8);
                }
                const auto count = ::read(master, padding, std::min(queued, sizeof(padding)));
                if (count <= 0)
                {
                    std::_Exit(9);
                }
                queued -= static_cast<usize>(count);
            }
            if (::poll(&available, 1, 2000) != 1 || ::read(master, bytes, sizeof(bytes)) != 1 ||
                bytes[0] != '>' || ::write(master, "y", 1) != 1)
            {
                std::_Exit(10);
            }
            contender.join();
            if (input != 'y' || put_character('#', out) != '#' || ::close(STDOUT_FILENO) != 0 ||
                ::write(master, "z", 1) != 1)
            {
                std::_Exit(11);
            }
            *logic_compat_darwin_error() = 123;
            std::_Exit(get_character(standard_input_pointer) == 'z' && stream_error(out) &&
                               *logic_compat_darwin_error() == 123
                           ? 0
                           : 13);
        },
        ::testing::ExitedWithCode(0), "");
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
