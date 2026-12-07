// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include <gnu/libc-version.h>
#include <gtest/gtest.h>
#include <pthread.h>
#include <sys/prctl.h>
#include <ucontext.h>
#include <unistd.h>

namespace
{
using namespace logic_compat;

std::vector<std::jthread> workers;
std::atomic<int> cleanups{0};
int protected_count = 0;
bool barged = false;
volatile std::sig_atomic_t caught_abort = 0;
volatile std::sig_atomic_t handler_output = STDERR_FILENO;
enum PipeState : std::sig_atomic_t
{
    unchecked,
    unblocked,
    blocked,
    thread_pending,
    process_pending
};
constexpr int pending_payload = 0x4358;
volatile std::sig_atomic_t pipe_at_entry = unchecked;
volatile std::sig_atomic_t fault_tid = 0;

void hold_error_stream()
{
    if (::strverscmp(::gnu_get_libc_version(), "2.43") < 0)
    {
        // Only the older fallback reports to the host stderr stream. Keep the
        // death-test capture there and make a write to descriptor 2 fail.
        const int capture = ::dup(STDERR_FILENO);
        if (capture < 0)
        {
            std::_Exit(1);
        }
        FILE* redirected = ::fdopen(capture, "w");
        if (!redirected)
        {
            std::_Exit(1);
        }
        stderr = redirected;
        handler_output = capture;
        int broken_pipe[2];
        if (::pipe(broken_pipe) != 0 || ::close(broken_pipe[0]) != 0 ||
            ::dup2(broken_pipe[1], STDERR_FILENO) != STDERR_FILENO || ::close(broken_pipe[1]) != 0)
        {
            std::_Exit(1);
        }
    }
    ::flockfile(stderr);
}

void record_abort(int)
{
    if (caught_abort)
    {
        std::_Exit(2);
    }
    caught_abort = 1;
    constexpr char marker[] = "fixture: SIGABRT handler returned\n";
    if (::write(handler_output, marker, sizeof(marker) - 1) != sizeof(marker) - 1)
    {
        std::_Exit(3);
    }
}

void check_pipe_at_abort(int signal, siginfo_t*, void* context)
{
    // Check the mask at delivery. A signal trampoline (including TSan's)
    // can block additional signals for the duration of the callback.
    const sigset_t& mask = static_cast<const ucontext_t*>(context)->uc_sigmask;
    sigset_t pending;
    const bool had_pending = pipe_at_entry == thread_pending || pipe_at_entry == process_pending;
    if (::gettid() != fault_tid || ::sigpending(&pending) != 0 ||
        ::sigismember(&mask, SIGPIPE) != (pipe_at_entry != unblocked) ||
        ::sigismember(&pending, SIGPIPE) != had_pending)
    {
        std::_Exit(4);
    }
    if (had_pending)
    {
        // The observer, after C8 has finished, verifies the original queue entry
        // and that the diagnostic didn't leave a signal in the other queue.
        sigset_t pipe_signal;
        ::sigemptyset(&pipe_signal);
        ::sigaddset(&pipe_signal, SIGPIPE);
        siginfo_t info{};
        constexpr timespec no_wait{};
        if (::sigtimedwait(&pipe_signal, &info, &no_wait) != SIGPIPE || info.si_code != SI_QUEUE ||
            info.si_value.sival_int != pending_payload || ::sigpending(&pending) != 0 ||
            ::sigismember(&pending, SIGPIPE) != 0)
        {
            std::_Exit(6);
        }
    }
    record_abort(signal);
}

void prepare_pipe_state()
{
    if (pipe_at_entry == unchecked)
    {
        return;
    }
    fault_tid = ::gettid();
    sigset_t pipe_signal;
    ::sigemptyset(&pipe_signal);
    ::sigaddset(&pipe_signal, SIGPIPE);
    sigval payload{};
    payload.sival_int = pending_payload;
    if (::pthread_sigmask(pipe_at_entry == unblocked ? SIG_UNBLOCK : SIG_BLOCK, &pipe_signal,
                          nullptr) != 0 ||
        (pipe_at_entry == thread_pending &&
         ::pthread_sigqueue(::pthread_self(), SIGPIPE, payload) != 0) ||
        (pipe_at_entry == process_pending && ::sigqueue(::getpid(), SIGPIPE, payload) != 0))
    {
        std::_Exit(5);
    }
}

void start_worker(int (*callback)())
{
    workers.emplace_back(
        [callback]
        {
            prepare_pipe_state();
            if (const int error = callback())
            {
                std::fprintf(stderr, "unfair-lock worker failed: %d\n", error);
                std::_Exit(EXIT_FAILURE);
            }
        });
}

void join_workers()
{
    workers.clear();
}

void finished_cleanup()
{
    ++cleanups;
}

void increment_payload()
{
    // This write inside the guest's critical section is instrumented in the host TSan build.
    ++protected_count;
}

void observed_barge()
{
    barged = true;
}

class UnfairLock : public ::testing::TestWithParam<const char*>
{
  protected:
    void run(std::string mode)
    {
        const char* root = std::getenv("MACCOMPAT_UNFAIR_LOCK_FIXTURES");
        ASSERT_NE(root, nullptr);
        const auto path = std::filesystem::path(root) / GetParam();
        const std::array hooks{macho::host_function("_start_worker", start_worker),
                               macho::host_function("_join_workers", join_workers),
                               macho::host_function("_finished_cleanup", finished_cleanup),
                               macho::host_function("_increment_payload", increment_payload),
                               macho::host_function("_observed_barge", observed_barge)};
        const auto system = runtime::host_images();
        std::vector<macho::HostImage> hosts(system.begin(), system.end());
        hosts.push_back({"/usr/lib/libUnfairLockFixture.dylib", hooks});
        const auto graph = macho::bind_graph(
            path, path.parent_path(), macho::AbsoluteInstallNames::under_provider_root, hosts);
        ASSERT_TRUE(graph) << graph.error().message;
        char name[] = "unfair-lock";
        char* args[] = {name, mode.data(), nullptr};
        ::alarm(8);
        const auto result = runtime::run_main(*graph, 2, args);
        EXPECT_TRUE(result) << result.error().message;
        if (result)
        {
            EXPECT_EQ(*result, 0) << "unfair-lock/main.c:" << *result;
        }
        if (mode == "close")
        {
            EXPECT_EQ(cleanups.load(), 1) << "worker destructor did not finish during launch close";
        }
        join_workers();
        ::alarm(0);
    }

    void run_invalid(const char* mode)
    {
        // Piped core handlers can ignore RLIMIT_CORE. These subprocesses must die by SIGABRT.
        if (::prctl(PR_SET_DUMPABLE, 0L) != 0)
        {
            // Keep the fallback visible in the test log, separate from captured death diagnostics.
            ::dprintf(STDOUT_FILENO, "fixture: retaining inherited dumpability (errno %d)\n",
                      errno);
        }
        run(mode);
    }

    void run_broken_stream(PipeState state)
    {
        int broken_pipe[2];
        if (::pipe(broken_pipe) != 0 || ::close(broken_pipe[0]) != 0)
        {
            std::_Exit(1);
        }
        FILE* stream = ::fdopen(broken_pipe[1], "w");
        if (!stream)
        {
            std::_Exit(1);
        }
        stderr = stream; // Descriptor 2 remains the usable death-test capture.
        ::flockfile(stderr);
        pipe_at_entry = state;
        struct sigaction observer{};
        ::sigemptyset(&observer.sa_mask);
        observer.sa_flags = SA_SIGINFO;
        observer.sa_sigaction = check_pipe_at_abort;
        if (::sigaction(SIGABRT, &observer, nullptr) != 0 ||
            std::signal(SIGPIPE, SIG_DFL) == SIG_ERR)
        {
            std::_Exit(1);
        }
        run_invalid("peer");
        ::funlockfile(stderr);
    }
};

TEST_P(UnfairLock, PublishesOwnerAndProtectedDataAcrossWaitAndWake)
{
    protected_count = 0;
    barged = false;
    run("normal");
    EXPECT_EQ(protected_count, 600);
    RecordProperty("unlocker_reacquired_before_waiter", barged);
}

TEST_P(UnfairLock, ExitHandlerReleasesWaiterInWorkerKeyDestructor)
{
    for (int launch = 0; launch < 2; ++launch)
    {
        cleanups = 0;
        ASSERT_NO_FATAL_FAILURE(run("close"));
    }
}

TEST_P(UnfairLock, RejectsInvalidOperations)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(run_invalid("recursive"), ::testing::KilledBySignal(SIGABRT), "recursive lock");
    EXPECT_EXIT(run_invalid("peer"), ::testing::KilledBySignal(SIGABRT), "unlock by non-owner");
    EXPECT_EXIT(
        {
            hold_error_stream();
            struct sigaction observer{};
            observer.sa_handler = record_abort;
            ::sigemptyset(&observer.sa_mask);
            if (::sigaction(SIGABRT, &observer, nullptr) != 0)
            {
                std::_Exit(1);
            }
            run_invalid("peer");
            ::funlockfile(stderr);
        },
        ::testing::KilledBySignal(SIGABRT),
        "os_unfair_lock: unlock by non-owner[^\n]*\nfixture: SIGABRT handler returned");
    EXPECT_EXIT(run_invalid("empty"), ::testing::KilledBySignal(SIGABRT), "unlock by non-owner");
    EXPECT_EXIT(run_invalid("zero-pointer"), ::testing::KilledBySignal(SIGABRT),
                "aligned four-byte lock");
    EXPECT_EXIT(run_invalid("misaligned"), ::testing::KilledBySignal(SIGABRT),
                "aligned four-byte lock");
    EXPECT_EXIT(
        {
            sigset_t masked;
            ::sigemptyset(&masked);
            ::sigaddset(&masked, SIGABRT);
            struct sigaction observer{};
            observer.sa_handler = record_abort;
            ::sigemptyset(&observer.sa_mask);
            if (::sigaction(SIGABRT, &observer, nullptr) != 0 ||
                ::pthread_sigmask(SIG_BLOCK, &masked, nullptr) != 0)
            {
                std::_Exit(1);
            }
            run_invalid("bad-tag");
        },
        ::testing::KilledBySignal(SIGABRT), "invalid owner tag");
    EXPECT_EXIT(run_invalid("abandon"), ::testing::KilledBySignal(SIGABRT),
                "not a live guest thread");
}

TEST_P(UnfairLock, BrokenHostErrorStreamPreservesFaultThreadPipeState)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    const char* output =
        ::strverscmp(::gnu_get_libc_version(), "2.43") < 0
            ? "^fixture: SIGABRT handler returned\n$"
            : "os_unfair_lock: unlock by non-owner[^\n]*\nfixture: SIGABRT handler returned";
    EXPECT_EXIT(run_broken_stream(unblocked), ::testing::KilledBySignal(SIGABRT), output);
    EXPECT_EXIT(run_broken_stream(blocked), ::testing::KilledBySignal(SIGABRT), output);
    EXPECT_EXIT(run_broken_stream(thread_pending), ::testing::KilledBySignal(SIGABRT), output);

    // The re-exec'd child and its runtime threads must all inherit a blocked
    // SIGPIPE so that a process-directed signal really stays pending.
    sigset_t pipe_signal, saved;
    ::sigemptyset(&pipe_signal);
    ::sigaddset(&pipe_signal, SIGPIPE);
    ASSERT_EQ(::pthread_sigmask(SIG_BLOCK, &pipe_signal, &saved), 0);
    EXPECT_EXIT(run_broken_stream(process_pending), ::testing::KilledBySignal(SIGABRT), output);
    ASSERT_EQ(::pthread_sigmask(SIG_SETMASK, &saved, nullptr), 0);
}

INSTANTIATE_TEST_SUITE_P(Fixups, UnfairLock, ::testing::Values("classic", "chained"));

} // namespace
