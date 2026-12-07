// SPDX-License-Identifier: GPL-3.0-or-later
#include "pthread_keys.hpp"

#include "exit_handlers.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <limits>
#include <linux/futex.h>
#include <mutex>
#include <new>
#include <poll.h>
#include <signal.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <utility>

namespace logic_compat::runtime
{
namespace
{
constinit std::mutex keys_mutex;
GuestThreadKeys* active = nullptr;
constexpr int darwin_einval = 22;
constexpr int darwin_eagain = 35;
constexpr int darwin_enotsup = 45;
constexpr int darwin_enomem = 12;

// Synthetic task names: a fresh index and generation byte 3 (Darwin lock owner tag).
// Start above the Linux PID range. Never reissue a name, including across launches.
u32 last_name = 0x01000003;
constexpr u32 name_step = 0x100;
// Static ELF TLS keeps this word at a fixed offset from the NPTL thread descriptor,
// including when glibc reuses a descriptor for a thread that never enters the runtime.
[[gnu::tls_model("initial-exec")]] constinit thread_local u32 current_name = 0;
constinit thread_local bool keys_retired = false;

// Read the kernel's registration, never the glibc list or any of its mutexes. Linux
// exit_mm_release clears this head in futex_exit_release before waking CLONE_CHILD_CLEARTID.
// This requires NPTL's normal registration throughout user-mode execution; a
// native component replacing/unregistering glibc's robust list is outside this contract.
auto robust_list_head(pid_t tid) noexcept -> std::expected<void*, int>
{
    void* head = nullptr;
    size_t size = 0;
    if (::syscall(SYS_get_robust_list, tid, &head, &size) != 0)
    {
        if (errno == ESRCH)
        {
            return nullptr;
        }
        return std::unexpected(errno);
    }
    return head;
}

bool local_thread(pid_t leader, pid_t tid) noexcept
{
    if (::syscall(SYS_tgkill, leader, tid, 0) == 0)
    {
        return true;
    }
    if (errno != ESRCH)
    {
        std::abort();
    }
    return false;
}
} // namespace

GuestThreadKeys::GuestThreadKeys() : observer_(thread_exit)
{
    const std::scoped_lock lock(keys_mutex);
    active = this; // run_main already holds the exclusive guest launch scope.
}

GuestThreadKeys::~GuestThreadKeys()
{
    {
        // A closed observer reports successful arming without scheduling cleanup.
        const std::scoped_lock lock(keys_mutex);
        closing_ = true;
    }
    observer_.close();
    const std::scoped_lock lock(keys_mutex);
    active = nullptr;
}

bool GuestThreadKeys::usable(u64 key) noexcept
{
    return active && (key == swift_runtime_key ||
                      (key >= first_key && key - first_key < active->keys_.size() &&
                       active->keys_[key - first_key].allocated));
}

auto GuestThreadKeys::Pthread::value(u64 key) noexcept -> const void*&
{
    return key == swift_runtime_key ? reserved_tsd[swift_runtime_key - 4] : values[key - first_key];
}

int GuestThreadKeys::init_reserved(int key, KeyDestructor destructor) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (!active || key < 10 || key >= static_cast<int>(first_key))
    {
        return darwin_einval;
    }
    if (key != swift_runtime_key)
    {
        return darwin_enotsup;
    }
    if (!active->swift_slot_.allocated)
    {
        active->swift_slot_ = {true, destructor};
    }
    return 0;
}

int GuestThreadKeys::create(u64* key, KeyDestructor destructor) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (!active || !key)
    {
        return darwin_einval;
    }
    auto& keys = active->keys_;
    const auto free = std::ranges::find(keys, false, &Slot::allocated);
    if (free == keys.end())
    {
        return darwin_eagain;
    }
    *free = {true, destructor};
    *key = first_key + static_cast<u64>(free - keys.begin());
    return 0;
}

int GuestThreadKeys::remove(u64 key) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (key < first_key || !usable(key))
    {
        return darwin_einval;
    }
    const auto index = key - first_key;
    active->keys_[index] = {};
    for (auto& [name, thread] : active->threads_)
    {
        thread.pthread.values[index] = nullptr;
    }
    return 0;
}

void* GuestThreadKeys::get(u64 key) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (!usable(key))
    {
        return nullptr;
    }
    const auto found = active->threads_.find(current_name);
    return found == active->threads_.end() ? nullptr
                                           : const_cast<void*>(found->second.pthread.value(key));
}

int GuestThreadKeys::set(u64 key, const void* value) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (!usable(key))
    {
        return darwin_einval;
    }
    if (value)
    {
        const auto thread = active->ensure_current(Registration::keys);
        if (!thread)
        {
            return thread.error();
        }
        (*thread)->value(key) = value;
    }
    else if (const auto found = active->threads_.find(current_name);
             found != active->threads_.end())
    {
        found->second.pthread.value(key) = nullptr;
    }
    if (key == swift_runtime_key)
    {
        // Even a first set to null claims the private slot with no destructor.
        active->swift_slot_.allocated = true;
    }
    return 0;
}

auto GuestThreadKeys::Thread::matches_nptl_owner(pid_t tid, u32 registered_name) const noexcept
    -> std::expected<bool, int>
{
    const auto head = robust_list_head(tid);
    if (!head)
    {
        return std::unexpected(head.error());
    }
    if (*head != owner_robust_head)
    {
        return false;
    }
    // A concurrent exit may unmap the TLS. With both counts zero CMP_REQUEUE
    // only compares the word: no waiter sleeps, wakes or moves to the unused target.
    u32 unused_target = 0;
    long result;
    do
    {
        result = ::syscall(SYS_futex, owner_tls_name, FUTEX_CMP_REQUEUE_PRIVATE, 0, 0,
                           &unused_target, registered_name);
    } while (result < 0 && errno == EINTR);
    if (result == 0)
    {
        // Don't authenticate bytes from a stack repurposed during this comparison.
        const auto after = robust_list_head(tid);
        if (!after)
        {
            return std::unexpected(after.error());
        }
        return *after == owner_robust_head;
    }
    if (errno == EAGAIN || errno == EFAULT)
    {
        return false;
    }
    return std::unexpected(errno);
}

bool GuestThreadKeys::Thread::exited(u32 registered_name, LivenessCheck check) const noexcept
{
    if (!published())
    {
        return false;
    }
    // The fork caller becomes the child leader, retaining its descriptor and TLS.
    // The group leader's TID cannot be recycled within this process.
    const pid_t leader = ::getpid();
    const auto leader_match = matches_nptl_owner(leader, registered_name);
    if (!leader_match)
    {
        if (check == LivenessCheck::reclaim)
        {
            return false;
        }
        std::abort();
    }
    if (*leader_match)
    {
        return false;
    }
    if (owner_tid == leader)
    {
        return true;
    }

    // A single mismatch rules out the original owner. A match without a task pin
    // suffices to defer reclamation, but not to return the handle to a guest.
    const auto definitely_gone = [&]
    {
        if (!local_thread(leader, owner_tid))
        {
            return true;
        }
        const auto match = matches_nptl_owner(owner_tid, registered_name);
        return match.has_value() && !*match;
    };
    if (check == LivenessCheck::reclaim)
    {
        return definitely_gone();
    }

    // Bind the membership, robust registration and TLS comparisons to one task, not
    // several incarnations of a numeric TID. The pin lasts only for this lookup.
#ifdef SYS_pidfd_open
    // Linux 6.9 UAPI: PIDFD_THREAD is O_EXCL, including on hosts whose libc
    // headers predate the flag. An older kernel rejects it and takes the fallback.
    constexpr unsigned pidfd_thread = O_EXCL;
    const int fd = static_cast<int>(::syscall(SYS_pidfd_open, owner_tid, pidfd_thread));
    if (fd >= 0)
    {
        const bool member = local_thread(leader, owner_tid);
        const auto match = member ? matches_nptl_owner(owner_tid, registered_name) : false;
        pollfd pfd{fd, POLLIN, 0};
        long ready;
        do
        {
            ready = ::syscall(SYS_poll, &pfd, 1, 0);
        } while (ready < 0 && errno == EINTR);
        ::syscall(SYS_close, fd);
        if (ready < 0 || (ready && !(pfd.revents & (POLLIN | POLLHUP))))
        {
            std::abort();
        }
        return ready || !match.value();
    }
    if (errno == ESRCH)
    {
        return true;
    }
#endif

    // Without an FD, Linux's encoded per-thread scheduler clock selects only members
    // of this thread group. The disarmed timer pins the selected struct pid.
    const auto clock = static_cast<clockid_t>((~static_cast<u32>(owner_tid) << 3) | 6U);
    sigevent event{};
    event.sigev_notify = SIGEV_NONE;
    timer_t pin;
    if (::timer_create(clock, &event, &pin) != 0)
    {
        if (definitely_gone())
        {
            return true;
        }
        std::abort();
    }
    const auto match = matches_nptl_owner(owner_tid, registered_name);
    constexpr itimerspec disarmed{};
    const bool gone = ::timer_settime(pin, 0, &disarmed, nullptr) != 0;
    if ((gone && errno != ESRCH) || ::timer_delete(pin) != 0)
    {
        std::abort();
    }
    return gone || !match.value();
}

void GuestThreadKeys::Thread::publish_identity() noexcept
{
    owner_tid = ::gettid();
    owner_tls_name = &current_name;
    owner_robust_head = robust_list_head(0).value_or(nullptr);
    if (!owner_robust_head)
    {
        std::abort();
    }
}

auto GuestThreadKeys::ensure_current(Registration use) noexcept -> std::expected<Pthread*, int>
{
    auto entry = threads_.find(current_name);
    const bool for_keys = use == Registration::keys;
    if (entry != threads_.end() &&
        (for_keys ? entry->second.keys_armed : entry->second.published()))
    {
        return &entry->second.pthread;
    }
    if (closing_ || (for_keys && keys_retired))
    {
        return std::unexpected(darwin_einval);
    }
    // Identity alone needs no native TSD allocation: a first registration on the final
    // native destructor pass could leave both the allocation and its callback stranded.
    if (for_keys && !observer_.arm_current_thread())
    {
        return std::unexpected(darwin_enomem);
    }
    std::erase_if(threads_,
                  [](const auto& member)
                  {
                      return member.first != current_name &&
                             member.second.exited(member.first, LivenessCheck::reclaim);
                  });
    if (entry == threads_.end())
    {
        if (last_name > std::numeric_limits<u32>::max() - name_step)
        {
            return std::unexpected(darwin_eagain);
        }
        const u32 name = last_name + name_step;
        try
        {
            entry = threads_.try_emplace(name).first;
        }
        catch (const std::bad_alloc&)
        {
            return std::unexpected(darwin_enomem);
        }
        last_name = name;
        current_name = name;
    }
    auto& thread = entry->second;
    if (for_keys)
    {
        thread.keys_armed = true;
    }
    else
    {
        thread.publish_identity();
        thread.pthread.name = current_name;
    }
    return &thread.pthread;
}

void GuestThreadKeys::Pthread::validate_signature() const noexcept
{
    if (signature != reinterpret_cast<long>(this))
    {
        std::abort();
    }
}

void* GuestThreadKeys::self() noexcept
{
    const std::scoped_lock lock(keys_mutex);
    // pthread_self has no failure return. Never publish an unobserved or fictitious handle.
    if (!active)
    {
        std::abort();
    }
    const auto thread = active->ensure_current(Registration::identity);
    if (!thread)
    {
        std::abort();
    }
    (*thread)->validate_signature();
    return *thread;
}

auto GuestThreadKeys::live_pthread(Threads::iterator entry) noexcept -> Pthread*
{
    if (entry == threads_.end() || !entry->second.published())
    {
        return nullptr;
    }
    if (entry->first != current_name && entry->second.exited(entry->first, LivenessCheck::resolve))
    {
        threads_.erase(entry);
        return nullptr;
    }
    return &entry->second.pthread;
}

u32 GuestThreadKeys::mach_thread(const void* pthread) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (active && pthread)
    {
        for (auto entry = active->threads_.begin(); entry != active->threads_.end(); ++entry)
        {
            if (&entry->second.pthread == pthread)
            {
                if (auto* live = active->live_pthread(entry))
                {
                    live->validate_signature();
                    return entry->first;
                }
                break;
            }
        }
    }
    return 0;
}

void* GuestThreadKeys::from_mach_thread(u32 name) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    return active ? active->live_pthread(active->threads_.find(name)) : nullptr;
}

void GuestThreadKeys::drain_values() noexcept
{
    std::unique_lock lock(keys_mutex);
    auto& scope = *active; // The resident observer pins this scope for the entire drain.
    const auto found = scope.threads_.find(current_name);
    if (found == scope.threads_.end())
    {
        return;
    }
    auto& thread = found->second.pthread;
    for (int pass = 0; pass < 4; ++pass)
    {
        bool called = false;
        const auto drain = [&](const void*& slot, KeyDestructor destructor)
        {
            auto* value = std::exchange(slot, nullptr);
            if (value && destructor)
            {
                called = true;
                lock.unlock();
                destructor(const_cast<void*>(value));
                lock.lock();
            }
        };
        for (usize i = 0; i < thread.values.size(); ++i)
        {
            drain(thread.values[i], scope.keys_[i].destructor);
        }
        // Modern Darwin visits static keys after dynamic keys on every pass.
        drain(thread.value(swift_runtime_key), scope.swift_slot_.destructor);
        if (!called)
        {
            break;
        }
    }
}

void GuestThreadKeys::thread_exit() noexcept
{
    GuestExitScope::run_worker_cleanup(drain_values);
    // Retirement is host-only, even if shutdown declined to call guest destructors.
    const std::scoped_lock lock(keys_mutex);
    keys_retired = true;
    const auto found = active->threads_.find(current_name);
    if (found == active->threads_.end())
    {
        return;
    }
    if (!found->second.published())
    {
        active->threads_.erase(found);
        current_name = 0;
        return;
    }
    // Later native destructors can still run guest code that compares thread identities.
    // The published name stays valid until the host thread itself is exiting.
    found->second.keys_armed = false;
    found->second.pthread.values.fill(nullptr);
    found->second.pthread.value(swift_runtime_key) = nullptr;
}

} // namespace logic_compat::runtime
