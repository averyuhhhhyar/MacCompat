// SPDX-License-Identifier: GPL-3.0-or-later
#include "unfair_lock.hpp"

#include "pthread_keys.hpp"

#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string_view>

#include <gnu/libc-version.h>
#include <pthread.h>
#include <unistd.h>

// These checks are terminal in Release builds too. The loaded libc owns
// abnormal termination, including its handling of concurrent host fork.
#pragma push_macro("NDEBUG")
#undef NDEBUG
#include <cassert>
#pragma pop_macro("NDEBUG")

namespace logic_compat::runtime
{
namespace
{

// Intel libplatform: the cached thread name ends in binary 11. Only bit 0
// changes on contention; setting that bit recovers the borrowed name.
constexpr u32 no_waiters = 1;
using Word = std::atomic_ref<u32>;
static_assert(sizeof(u32) == 4 && Word::required_alignment == 4 && Word::is_always_lock_free);

int write_diagnostic_line(int descriptor, std::string_view line) noexcept
{
    while (!line.empty())
    {
        const ssize_t count = ::write(descriptor, line.data(), line.size());
        if (count > 0)
        {
            line.remove_prefix(static_cast<usize>(count));
        }
        else if (count == 0 || errno != EINTR)
        {
            return count == 0 ? EIO : errno;
        }
    }
    return 0;
}

bool discard_write_signal(int signal) noexcept
{
    sigset_t one_signal;
    ::sigemptyset(&one_signal);
    ::sigaddset(&one_signal, signal);
    constexpr timespec no_wait{};
    int result;
    do
    {
        result = ::sigtimedwait(&one_signal, nullptr, &no_wait);
    } while (result < 0 && errno == EINTR);
    return result == signal || (result < 0 && errno == EAGAIN);
}

void write_fatal_diagnostic(int descriptor, std::string_view line) noexcept
{
    sigset_t write_signals, previous_mask;
    ::sigemptyset(&write_signals);
    ::sigaddset(&write_signals, SIGPIPE);
    ::sigaddset(&write_signals, SIGXFSZ);
    if (::pthread_sigmask(SIG_BLOCK, &write_signals, &previous_mask) != 0)
    {
        return;
    }

    sigset_t pending;
    // sigpending reports the union of thread and process queues. If either
    // already contains a protected signal, leave both queues untouched.
    if (::sigpending(&pending) == 0 && ::sigismember(&pending, SIGPIPE) == 0 &&
        ::sigismember(&pending, SIGXFSZ) == 0)
    {
        const int error = write_diagnostic_line(descriptor, line);
        if (error == EPIPE || error == EFBIG)
        {
            const int generated = error == EPIPE ? SIGPIPE : SIGXFSZ;
            if (!discard_write_signal(generated))
            {
                ::sigdelset(&write_signals, generated); // Unsafe to unblock this one before abort.
            }
        }
    }
    for (const int signal : {SIGPIPE, SIGXFSZ})
    {
        if (::sigismember(&previous_mask, signal) == 1)
        {
            ::sigdelset(&write_signals, signal);
        }
    }
    ::pthread_sigmask(SIG_UNBLOCK, &write_signals, nullptr);
}

void abort_if_assert_locks_stderr(std::string_view line) noexcept
{
    // Noble's assertion reporter flushes stderr. Its abort() does not. Choose
    // by the loaded libc, including when the binary was built on a newer host.
    if (::strverscmp(::gnu_get_libc_version(), "2.43") < 0)
    {
        // The embedding host must not reassign, reopen or close this stream
        // during the terminal diagnostic. A peer may hold its FILE lock.
        const int descriptor = stderr ? ::fileno_unlocked(stderr) : -1;
        if (descriptor >= 0)
        {
            write_fatal_diagnostic(descriptor, line);
        }
        std::abort();
    }
}

#define MACCOMPAT_UNFAIR_LOCK_FAILURE(reason)                                                      \
    do                                                                                             \
    {                                                                                              \
        abort_if_assert_locks_stderr(reason "\n");                                                 \
        assert(false && reason);                                                                   \
    } while (false)

Word guest_word(void* address) noexcept
{
    if (!address || reinterpret_cast<uptr>(address) % Word::required_alignment != 0)
    {
        MACCOMPAT_UNFAIR_LOCK_FAILURE("os_unfair_lock: expected an aligned four-byte lock");
    }
    return Word(*static_cast<u32*>(address));
}

u32 current_owner() noexcept
{
    const u32 name = GuestThreadKeys::mach_thread(GuestThreadKeys::self());
    if ((name & 3U) != 3U)
    {
        MACCOMPAT_UNFAIR_LOCK_FAILURE("os_unfair_lock: invalid current thread name");
    }
    return name;
}

struct Waiter
{
    const void* address;
    Waiter* next;
    std::condition_variable changed;
    bool notified = false;
};

constinit std::mutex wait_mutex;
Waiter* waiters = nullptr;

Waiter* find_waiter(const void* address) noexcept
{
    for (auto* waiter = waiters; waiter; waiter = waiter->next)
    {
        if (waiter->address == address && !waiter->notified)
        {
            return waiter;
        }
    }
    return nullptr;
}

void wait_for_unlock(std::unique_lock<std::mutex>& lock, const void* address, Word word)
{
    Waiter waiter{address, waiters, {}};
    waiters = &waiter;
    // The identity registry has no exit notification for lock owners. Recheck
    // liveness if an owner exits without releasing a contended word.
    while (!waiter.changed.wait_for(lock, std::chrono::seconds(1),
                                    [&]
                                    {
                                        return waiter.notified;
                                    }))
    {
        const u32 state = word.load(std::memory_order_relaxed);
        if (state && !GuestThreadKeys::from_mach_thread(state | no_waiters) &&
            word.load(std::memory_order_relaxed) == state)
        {
            MACCOMPAT_UNFAIR_LOCK_FAILURE("os_unfair_lock: lock owner is not a live guest thread");
        }
    }
    auto** link = &waiters;
    while (*link != &waiter)
    {
        link = &(*link)->next;
    }
    *link = waiter.next;
}

} // namespace

void unfair_lock_lock(void* address) noexcept
{
    const auto word = guest_word(address);
    const u32 self = current_owner();
    u32 observed = 0;
    if (word.compare_exchange_strong(observed, self, std::memory_order_acquire))
    {
        return;
    }

    std::unique_lock lock(wait_mutex);
    for (;;)
    {
        observed = 0;
        const u32 desired = find_waiter(address) ? self & ~no_waiters : self;
        if (word.compare_exchange_strong(observed, desired, std::memory_order_acquire))
        {
            return;
        }
        const u32 owner = observed | no_waiters;
        if ((owner & 3U) != 3U)
        {
            MACCOMPAT_UNFAIR_LOCK_FAILURE("os_unfair_lock: invalid owner tag");
        }
        if (owner == self)
        {
            MACCOMPAT_UNFAIR_LOCK_FAILURE("os_unfair_lock: recursive lock");
        }
        const u32 contended = observed & ~no_waiters;
        if (observed != contended &&
            !word.compare_exchange_strong(observed, contended, std::memory_order_relaxed))
        {
            continue;
        }
        // A tagged unlock now needs wait_mutex: the owner cannot release and
        // retire between this check and publication of the waiter's stack node.
        if (!GuestThreadKeys::from_mach_thread(owner))
        {
            MACCOMPAT_UNFAIR_LOCK_FAILURE("os_unfair_lock: lock owner is not a live guest thread");
        }
        wait_for_unlock(lock, address, word);
    }
}

void unfair_lock_unlock(void* address) noexcept
{
    const auto word = guest_word(address);
    const u32 self = current_owner();
    u32 observed = self;
    if (word.compare_exchange_strong(observed, 0, std::memory_order_release))
    {
        return;
    }
    const std::scoped_lock lock(wait_mutex);
    observed = self & ~no_waiters;
    if (!word.compare_exchange_strong(observed, 0, std::memory_order_release))
    {
        MACCOMPAT_UNFAIR_LOCK_FAILURE("os_unfair_lock: unlock by non-owner");
    }
    if (auto* waiter = find_waiter(address))
    {
        waiter->notified = true;
        waiter->changed.notify_one();
    }
}

} // namespace logic_compat::runtime
