// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/pthread.hpp>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace logic_compat::darwin
{
namespace
{

constexpr std::uint64_t static_mutex_signature = 0x32aaaba7;
constexpr std::uint64_t static_condition_signature = 0x3cb0b1bb;
constexpr int invalid_argument = 22;

bool has_signature(const void* object, std::uint64_t expected) noexcept
{
    if (!object)
    {
        return false;
    }
    std::uint64_t signature;
    std::memcpy(&signature, object, sizeof(signature));
    return signature == expected;
}

// Only blocked calls occupy the queue. No host pointer survives in a guest mapping.
struct Waiter
{
    const void* object;
    const void* associated_mutex;
    Waiter* next;
    std::atomic<int> notified{0};
};

std::mutex queue_mutex;
Waiter* waiters = nullptr;
// Append in arrival order so a newly blocked thread cannot bypass an older mutex waiter.
Waiter** end_link = &waiters;

void park(std::unique_lock<std::mutex>& lock, const void* object, const void* associated_mutex)
{
    Waiter waiter{object, associated_mutex, nullptr};
    *end_link = &waiter;
    end_link = &waiter.next;
    const int saved_errno = errno;
    lock.unlock();
    waiter.notified.wait(0);
    // The notifier must finish using this stack node before it goes out of scope.
    lock.lock();
    errno = saved_errno;
}

bool wake(void* object, bool all) noexcept
{
    bool found = false;
    for (auto** link = &waiters; *link;)
    {
        auto* waiter = *link;
        if (waiter->object != object)
        {
            link = &waiter->next;
            continue;
        }
        *link = waiter->next;
        if (!*link)
        {
            end_link = link;
        }
        waiter->notified.store(1);
        waiter->notified.notify_one();
        found = true;
        if (!all)
        {
            break;
        }
    }
    return found;
}

unsigned char& lock_byte(void* mutex) noexcept
{
    return static_cast<unsigned char*>(mutex)[sizeof(static_mutex_signature)];
}

void acquire(std::unique_lock<std::mutex>& lock, void* mutex)
{
    if (lock_byte(mutex))
    {
        park(lock, mutex, nullptr);
    }
    lock_byte(mutex) = 1;
}

void release(void* mutex) noexcept
{
    // A contended unlock hands ownership directly to one queued caller.
    lock_byte(mutex) = wake(mutex, false) ? 1 : 0;
}

} // namespace

int mutex_lock(void* mutex) noexcept
{
    std::unique_lock lock(queue_mutex);
    if (!has_signature(mutex, static_mutex_signature))
    {
        return invalid_argument;
    }
    acquire(lock, mutex);
    return 0;
}

int mutex_unlock(void* mutex) noexcept
{
    std::lock_guard lock(queue_mutex);
    if (!has_signature(mutex, static_mutex_signature))
    {
        return invalid_argument;
    }
    release(mutex);
    return 0;
}

int condition_wait_nocancel(void* condition, void* mutex) noexcept
{
    std::unique_lock lock(queue_mutex);
    if (!has_signature(condition, static_condition_signature) ||
        !has_signature(mutex, static_mutex_signature) || !lock_byte(mutex))
    {
        return invalid_argument;
    }
    for (auto* waiter = waiters; waiter; waiter = waiter->next)
    {
        if (waiter->object == condition && waiter->associated_mutex != mutex)
        {
            return invalid_argument;
        }
    }
    // A broadcaster cannot observe the mutex release before the waiter is queued.
    release(mutex);
    park(lock, condition, mutex);
    acquire(lock, mutex);
    return 0;
}

int condition_broadcast(void* condition) noexcept
{
    std::lock_guard lock(queue_mutex);
    if (!has_signature(condition, static_condition_signature))
    {
        return invalid_argument;
    }
    wake(condition, true);
    return 0;
}

} // namespace logic_compat::darwin
