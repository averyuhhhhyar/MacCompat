// SPDX-License-Identifier: GPL-3.0-or-later
#include "pthread_keys.hpp"

#include "exit_handlers.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <mutex>
#include <new>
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
constexpr int darwin_enomem = 12;

// Synthetic task names: a fresh index and generation byte 3 (Darwin lock owner tag).
// Start above the Linux PID range. Never reissue a name, including across launches.
u32 last_name = 0x01000003;
constexpr u32 name_step = 0x100;
constinit thread_local u32 current_name = 0;
constinit thread_local bool keys_retired = false;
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

bool GuestThreadKeys::allocated(u64 key) noexcept
{
    return active && key >= first_key && key - first_key < active->keys_.size() &&
           active->keys_[key - first_key].allocated;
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
    if (!allocated(key))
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
    if (!allocated(key))
    {
        return nullptr;
    }
    const auto found = active->threads_.find(current_name);
    return found == active->threads_.end()
               ? nullptr
               : const_cast<void*>(found->second.pthread.values[key - first_key]);
}

int GuestThreadKeys::set(u64 key, const void* value) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (!allocated(key))
    {
        return darwin_einval;
    }
    if (!value)
    {
        if (const auto found = active->threads_.find(current_name); found != active->threads_.end())
        {
            found->second.pthread.values[key - first_key] = nullptr;
        }
        return 0;
    }
    const auto thread = active->ensure_current(Registration::keys);
    if (!thread)
    {
        return thread.error();
    }
    (*thread)->values[key - first_key] = value;
    return 0;
}

GuestThreadKeys::Thread::~Thread()
{
    if (stat_fd >= 0)
    {
        ::close(stat_fd);
    }
}

bool GuestThreadKeys::Thread::exited() const noexcept
{
    if (stat_fd < 0)
    {
        return false;
    }

    // Linux do_exit sets the kernel-internal PF_EXITING before clear_child_tid wakes
    // pthread_join. A pidfd can still poll as live. The open proc inode cannot follow TID reuse.
    constexpr unsigned pf_exiting = 0x4;
    char stat[1024];
    ssize_t size;
    do
    {
        size = ::pread(stat_fd, stat, sizeof(stat) - 1, 0);
    } while (size < 0 && errno == EINTR);
    if (size < 0 && errno == ESRCH)
    {
        return true;
    }
    if (size <= 0)
    {
        std::abort();
    }
    stat[size] = '\0';
    // comm can contain spaces, newlines, and ')'. Fields 3 through 8 precede flags.
    const char* comm_end = std::strrchr(stat, ')');
    unsigned flags;
    if (!comm_end || std::sscanf(comm_end + 1, " %*c %*d %*d %*d %*d %*d %u", &flags) != 1)
    {
        std::abort();
    }
    return (flags & pf_exiting) != 0;
}

void GuestThreadKeys::Thread::publish_identity() noexcept
{
    do
    {
        stat_fd = ::open("/proc/thread-self/stat", O_RDONLY | O_CLOEXEC);
    } while (stat_fd < 0 && errno == EINTR);
    if (stat_fd < 0 || exited())
    {
        std::abort();
    }
}

auto GuestThreadKeys::ensure_current(Registration use) noexcept -> std::expected<Pthread*, int>
{
    auto entry = threads_.find(current_name);
    const bool for_keys = use == Registration::keys;
    if (entry != threads_.end() &&
        (for_keys ? entry->second.keys_armed : entry->second.stat_fd >= 0))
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
                      return member.second.exited();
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
    if (entry == threads_.end() || entry->second.stat_fd < 0)
    {
        return nullptr;
    }
    if (entry->first != current_name && entry->second.exited())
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
    auto& values = found->second.pthread.values;
    for (int pass = 0; pass < 4; ++pass)
    {
        bool called = false;
        for (usize i = 0; i < values.size(); ++i)
        {
            auto* value = std::exchange(values[i], nullptr);
            auto destructor = scope.keys_[i].destructor;
            if (value && destructor)
            {
                called = true;
                lock.unlock();
                destructor(const_cast<void*>(value));
                lock.lock();
            }
        }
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
    if (found->second.stat_fd < 0)
    {
        active->threads_.erase(found);
        current_name = 0;
        return;
    }
    // Later native destructors can still run guest code that compares thread identities.
    // The published name stays valid until the host thread itself is exiting.
    found->second.keys_armed = false;
    found->second.pthread.values.fill(nullptr);
}

} // namespace logic_compat::runtime
