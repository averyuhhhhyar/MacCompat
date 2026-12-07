// SPDX-License-Identifier: GPL-3.0-or-later
#include "../exit_handlers.hpp"
#include "../pthread_keys.hpp"

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <latch>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <string>
#include <string_view>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include <gtest/gtest.h>

extern "C" void __lsan_do_leak_check() __attribute__((weak));

namespace logic_compat::runtime
{
namespace
{
bool ancestor_procfs = false;

TEST(PthreadIdentity, MissingTidAddressUsesOnlyVerifiedKernelJoinOrdering)
{
    EXPECT_EQ(nptl::leader_join_word("2.39", true, nullptr).value(), nullptr);
    EXPECT_EQ(nptl::leader_join_word("2.39", false, nullptr).value(), nullptr);
    EXPECT_EQ(nptl::leader_join_word("2.43", false, nullptr).value(), nullptr);
    EXPECT_EQ(nptl::leader_join_word("2.43", true, nullptr), std::unexpected(ENOTSUP));
    EXPECT_EQ(nptl::leader_join_word("unknown", false, nullptr), std::unexpected(ENOTSUP));
    u32 word = 2;
    EXPECT_EQ(nptl::leader_join_word("2.43", true, &word).value(), &word);
}

void* self_at_fd_limit()
{
    rlimit saved{};
    if (::getrlimit(RLIMIT_NOFILE, &saved) != 0)
    {
        ADD_FAILURE() << "getrlimit: " << errno;
        return nullptr;
    }
    const rlimit exhausted{0, saved.rlim_max};
    if (::setrlimit(RLIMIT_NOFILE, &exhausted) != 0)
    {
        ADD_FAILURE() << "setrlimit: " << errno;
        return nullptr;
    }
    const int fd = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    const int open_error = errno;
    void* handle = GuestThreadKeys::self();
    // RLIMIT_NOFILE is process-wide. Restore it before running any test diagnostics.
    if (::setrlimit(RLIMIT_NOFILE, &saved) != 0)
    {
        std::abort();
    }
    EXPECT_EQ(fd, -1);
    if (fd >= 0)
    {
        ::close(fd);
    }
    EXPECT_EQ(open_error, EMFILE);
    return handle;
}

TEST(PthreadIdentity, FirstSelfWithoutAnAvailableFileDescriptor)
{
    GuestThreadKeys keys;
    std::latch acquired(1), release(1);
    void* handle = nullptr;
    u32 name = 0;
    std::jthread worker(
        [&]
        {
            handle = self_at_fd_limit();
            name = GuestThreadKeys::mach_thread(handle);
            acquired.count_down();
            release.wait();
        });
    acquired.wait();
    EXPECT_NE(handle, nullptr);
    EXPECT_NE(name, 0U);
    EXPECT_EQ(GuestThreadKeys::from_mach_thread(name), handle);
    EXPECT_EQ(GuestThreadKeys::mach_thread(handle), name);
    release.count_down();
    worker.join();
    EXPECT_EQ(GuestThreadKeys::mach_thread(handle), 0U);
    EXPECT_EQ(GuestThreadKeys::from_mach_thread(name), nullptr);
}

int process_timer_count()
{
    std::ifstream timers("/proc/self/timers");
    int count = 0;
    for (std::string line; std::getline(timers, line);)
    {
        if (line.starts_with("ID:"))
        {
            ++count;
        }
    }
    EXPECT_TRUE(timers.eof() && !timers.bad());
    return count;
}

void* fork_handle = nullptr;
u32 fork_name = 0;

bool worker_resolves(void* handle, u32 name)
{
    bool resolved = false;
    std::jthread worker(
        [&]
        {
            resolved = GuestThreadKeys::from_mach_thread(name) == handle &&
                       GuestThreadKeys::mach_thread(handle) == name;
        });
    worker.join();
    return resolved;
}

void early_child_handler()
{
    if (fork_handle && !worker_resolves(fork_handle, fork_name))
    {
        ::_exit(42);
    }
}

TEST(PthreadIdentity, ChildWorkerCanResolveForkCallerBeforeItReenters)
{
    GuestThreadKeys keys;
    void* handle = self_at_fd_limit();
    const u32 name = GuestThreadKeys::mach_thread(handle);
    ASSERT_NE(name, 0U);
    fork_name = name;
    fork_handle = handle;
    const pid_t child = ::fork();
    fork_handle = nullptr;
    ASSERT_GE(child, 0);
    if (child == 0)
    {
        ::_exit(worker_resolves(handle, name) ? 0 : 1);
    }
    int status = 0;
    ASSERT_EQ(::waitpid(child, &status, 0), child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
    EXPECT_EQ(GuestThreadKeys::from_mach_thread(name), handle);
}

TEST(PthreadIdentity, JoiningWithoutLookingUpRetiredHandlesDoesNotAccumulateTimers)
{
    const int before = process_timer_count();
    for (int launch = 0; launch < 2; ++launch)
    {
        GuestThreadKeys keys;
        EXPECT_EQ(process_timer_count(), before);
        for (int i = 0; i < 16; ++i)
        {
            std::jthread worker(
                []
                {
                    EXPECT_NE(self_at_fd_limit(), nullptr);
                });
            worker.join();
            EXPECT_LE(process_timer_count(), before + 1);
        }
    }
    EXPECT_EQ(process_timer_count(), before);
}

void wait_for_stop(std::stop_token stop)
{
    std::latch release(1);
    std::stop_callback on_stop(stop,
                               [&]
                               {
                                   release.count_down();
                               });
    release.wait();
}

TEST(PthreadIdentity, JoinedBatchReleasesTimerQuotaWithoutFurtherIdentityCalls)
{
    GuestThreadKeys keys;
    const int before = process_timer_count();
    std::array publications{std::latch{1}, std::latch{1}, std::latch{1}, std::latch{1}};
    std::vector<std::jthread> workers;
    for (auto& published : publications)
    {
        workers.emplace_back(
            [&](std::stop_token stop)
            {
                EXPECT_NE(self_at_fd_limit(), nullptr);
                published.count_down();
                wait_for_stop(stop);
            });
        published.wait();
    }
    workers.clear();
    EXPECT_EQ(process_timer_count(), before);
}

int process_fd_count()
{
    return std::distance(std::filesystem::directory_iterator("/proc/self/fd"),
                         std::filesystem::directory_iterator{});
}

TEST(PthreadIdentity, ProcfsResolvesPeerWithoutThreadPidfdOrTimerQuota)
{
    GuestThreadKeys keys;
    std::latch published(1);
    void* handle = nullptr;
    u32 name = 0;
    std::jthread peer(
        [&](std::stop_token stop)
        {
            if (ancestor_procfs)
            {
                EXPECT_NE(std::filesystem::read_symlink("/proc/thread-self").filename(),
                          std::to_string(::gettid()));
            }
            handle = GuestThreadKeys::self();
            name = GuestThreadKeys::mach_thread(handle);
            published.count_down();
            wait_for_stop(stop);
        });
    published.wait();
    const int fds = process_fd_count(), timers = process_timer_count();
    std::jthread observer(
        [&]
        {
#ifdef SYS_pidfd_open
            // Model the old kernel's EINVAL in this thread only, not in the test runner.
            sock_filter filter[]{BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
                                 BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_pidfd_open, 0, 1),
                                 BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EINVAL),
                                 BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
            sock_fprog program{std::size(filter), filter};
            ASSERT_EQ(::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0), 0);
            ASSERT_EQ(::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program), 0);
#endif
            rlimit fd_limit{}, saved{};
            ASSERT_EQ(::getrlimit(RLIMIT_NOFILE, &fd_limit), 0);
            const int first_free = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
            ASSERT_GE(first_free, 0);
            ASSERT_EQ(::close(first_free), 0);
            ASSERT_EQ(::getrlimit(RLIMIT_SIGPENDING, &saved), 0);
            const rlimit none{0, saved.rlim_max};
            ASSERT_EQ(::setrlimit(RLIMIT_SIGPENDING, &none), 0);
            sigevent event{};
            event.sigev_notify = SIGEV_NONE;
            timer_t timer;
            if (::timer_create(CLOCK_THREAD_CPUTIME_ID, &event, &timer) == 0)
            {
                ADD_FAILURE() << "timer quota was not exhausted";
                EXPECT_EQ(::timer_delete(timer), 0);
            }
            else
            {
                EXPECT_EQ(errno, EAGAIN);
            }
            EXPECT_NE(name, 0U);
            const rlimit one_fd{static_cast<rlim_t>(first_free) + 1, fd_limit.rlim_max};
            if (::setrlimit(RLIMIT_NOFILE, &one_fd) != 0)
            {
                std::abort();
            }
            void* resolved = GuestThreadKeys::from_mach_thread(name);
            const auto reverse = GuestThreadKeys::mach_thread(handle);
            if (::setrlimit(RLIMIT_NOFILE, &fd_limit) != 0)
            {
                std::abort();
            }
            EXPECT_EQ(resolved, handle);
            EXPECT_EQ(reverse, name);
            EXPECT_EQ(process_fd_count(), fds);
            EXPECT_EQ(process_timer_count(), timers);
            peer.request_stop();
            peer.join();
            EXPECT_EQ(GuestThreadKeys::from_mach_thread(name), nullptr);
            EXPECT_EQ(GuestThreadKeys::mach_thread(handle), 0U);
            if (::setrlimit(RLIMIT_SIGPENDING, &saved) != 0)
            {
                std::abort();
            }
        });
    observer.join();
    EXPECT_EQ(process_fd_count(), fds);
    EXPECT_EQ(process_timer_count(), timers);
}

TEST(PthreadIdentity, JoinedBatchReleasesFdsWithoutFurtherIdentityCalls)
{
    GuestThreadKeys keys;
    const int before = process_fd_count();
    constexpr int count = 8;
    std::latch published(count);
    std::vector<std::jthread> workers;
    for (int i = 0; i < count; ++i)
    {
        workers.emplace_back(
            [&](std::stop_token stop)
            {
                GuestThreadKeys::self();
                published.count_down();
                wait_for_stop(stop);
            });
    }
    published.wait();
    workers.clear();
    EXPECT_EQ(process_fd_count(), before);
}

TEST(PthreadIdentity, PublicationNeedsNeitherQuotaAndPeerLookupWorksAtEmfile)
{
    GuestThreadKeys keys;
    std::latch parked(1), release(1);
    void* peer = nullptr;
    u32 name = 0;
    std::jthread worker(
        [&]
        {
            peer = GuestThreadKeys::self();
            name = GuestThreadKeys::mach_thread(peer);
            parked.count_down();
            release.wait();
        });
    parked.wait();
    rlimit fds{}, signals{};
    if (::getrlimit(RLIMIT_NOFILE, &fds) || ::getrlimit(RLIMIT_SIGPENDING, &signals))
    {
        std::abort();
    }
    const rlimit no_fds{0, fds.rlim_max}, no_signals{0, signals.rlim_max};
    if (::setrlimit(RLIMIT_NOFILE, &no_fds) || ::setrlimit(RLIMIT_SIGPENDING, &no_signals))
    {
        std::abort();
    }
    void* self = GuestThreadKeys::self();
    if (::setrlimit(RLIMIT_SIGPENDING, &signals))
    {
        std::abort();
    }
    void* resolved = GuestThreadKeys::from_mach_thread(name);
    const auto reverse = GuestThreadKeys::mach_thread(peer);
    if (::setrlimit(RLIMIT_NOFILE, &fds))
    {
        std::abort();
    }
    release.count_down();
    EXPECT_NE(self, nullptr);
    EXPECT_NE(name, 0U);
    EXPECT_EQ(resolved, peer);
    EXPECT_EQ(reverse, name);
}

struct KeyPhases
{
    u64 key{};
    pthread_key_t native_key{};
    int guest_calls = 0;
    int native_calls = 0;
};

void rearm_guest_key(void* arg)
{
    auto& state = *static_cast<KeyPhases*>(arg);
    ++state.guest_calls;
    EXPECT_EQ(GuestThreadKeys::get(state.key), nullptr);
    EXPECT_EQ(GuestThreadKeys::set(state.key, arg), 0);
    EXPECT_EQ(GuestThreadKeys::get(state.key), arg);
    if (state.guest_calls == 4)
    {
        EXPECT_EQ(::pthread_setspecific(state.native_key, arg), 0);
    }
}

void after_guest_teardown(void* arg)
{
    auto& state = *static_cast<KeyPhases*>(arg);
    ++state.native_calls;
    EXPECT_EQ(state.guest_calls, 4);
    EXPECT_EQ(GuestThreadKeys::get(state.key), nullptr);
    EXPECT_NE(GuestThreadKeys::set(state.key, arg), 0);
    EXPECT_EQ(GuestThreadKeys::get(state.key), nullptr);
    EXPECT_EQ(GuestThreadKeys::set(state.key, nullptr), 0);
}

TEST(PthreadIdentity, NativeReentryCannotRestartFinishedGuestKeyDestruction)
{
    GuestThreadKeys keys;
    GuestExitScope exits;
    KeyPhases state;
    ASSERT_EQ(GuestThreadKeys::create(&state.key, rearm_guest_key), 0);
    ASSERT_EQ(::pthread_key_create(&state.native_key, after_guest_teardown), 0);
    std::jthread worker(
        [&]
        {
            EXPECT_EQ(GuestThreadKeys::set(state.key, &state), 0);
        });
    worker.join();
    EXPECT_EQ(state.guest_calls, 4);
    EXPECT_EQ(state.native_calls, 1);
    EXPECT_EQ(::pthread_key_delete(state.native_key), 0);
}

} // namespace
} // namespace logic_compat::runtime

int main(int argc, char** argv)
{
    // Register before *any* test publishes an identity, independent of test order.
    if (::pthread_atfork(nullptr, nullptr, logic_compat::runtime::early_child_handler) != 0)
    {
        return EXIT_FAILURE;
    }
    ::testing::InitGoogleTest(&argc, argv);
    logic_compat::runtime::ancestor_procfs =
        argc == 2 && std::string_view(argv[1]) == "--ancestor-procfs";
    const int result = RUN_ALL_TESTS();
    if (logic_compat::runtime::ancestor_procfs)
    {
        // Only teardown needs a matching /proc: LSan enumerates /proc/<local-pid>/task at exit.
        if (::unshare(CLONE_NEWNS) != 0 ||
            ::mount(nullptr, "/", nullptr, MS_REC | MS_PRIVATE, nullptr) != 0 ||
            ::mount("proc", "/proc", "proc", MS_RDONLY | MS_NODEV | MS_NOEXEC | MS_NOSUID,
                    nullptr) != 0)
        {
            const bool denied = errno == EPERM || errno == EACCES;
            std::perror("mount private teardown procfs");
            // Only an uninstrumented run can finish without a matching mount on a restricted host.
            return denied && !__lsan_do_leak_check ? result : EXIT_FAILURE;
        }
        if (std::filesystem::read_symlink("/proc/self") != std::to_string(::getpid()))
        {
            std::fputs("teardown procfs does not match local PID\n", stderr);
            return EXIT_FAILURE;
        }
    }
    return result;
}
