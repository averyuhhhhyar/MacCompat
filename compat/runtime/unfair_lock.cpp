// SPDX-License-Identifier: GPL-3.0-or-later
#include "unfair_lock.hpp"

#include "pthread_keys.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <mutex>

#include <pthread.h>
#include <unistd.h>

namespace logic_compat::runtime
{
namespace
{

// Intel libplatform: the cached thread name ends in binary 11. Only bit 0
// changes on contention; setting that bit recovers the borrowed name.
constexpr u32 no_waiters = 1;
using Word = std::atomic_ref<u32>;
static_assert(sizeof(u32) == 4 && Word::required_alignment == 4 && Word::is_always_lock_free);

[[noreturn]] void invalid_lock(const char* message) noexcept
{
    // Another thread may hold a FILE lock while waiting for this peer. Report
    // to the descriptor and deliver SIGABRT before any libc or runtime flush.
    ::dprintf(STDERR_FILENO, "os_unfair_lock: %s\n", message);
    std::raise(SIGABRT);

    // A returning handler is called once. If SIGABRT was masked, unblocking
    // the pending signal with its default action terminates the faulting process.
    std::signal(SIGABRT, SIG_DFL);
    sigset_t abort_signal;
    ::sigemptyset(&abort_signal);
    ::sigaddset(&abort_signal, SIGABRT);
    ::pthread_sigmask(SIG_UNBLOCK, &abort_signal, nullptr);
    std::raise(SIGABRT);
    std::abort();
}

Word guest_word(void* address) noexcept
{
    if (!address || reinterpret_cast<uptr>(address) % Word::required_alignment != 0)
    {
        invalid_lock("expected an aligned four-byte lock");
    }
    return Word(*static_cast<u32*>(address));
}

u32 current_owner() noexcept
{
    const u32 name = GuestThreadKeys::mach_thread(GuestThreadKeys::self());
    if ((name & 3U) != 3U)
    {
        invalid_lock("invalid current thread name");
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
            invalid_lock("lock owner is not a live guest thread");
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
            invalid_lock("invalid owner tag");
        }
        if (owner == self)
        {
            invalid_lock("recursive lock");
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
            invalid_lock("lock owner is not a live guest thread");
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
        invalid_lock("unlock by non-owner");
    }
    if (auto* waiter = find_waiter(address))
    {
        waiter->notified = true;
        waiter->changed.notify_one();
    }
}

} // namespace logic_compat::runtime
