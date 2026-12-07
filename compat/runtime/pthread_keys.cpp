// SPDX-License-Identifier: GPL-3.0-or-later
#include "pthread_keys.hpp"

#include "exit_handlers.hpp"

#include <algorithm>
#include <limits>
#include <mutex>
#include <new>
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

// A native thread ID can be reissued while a guest process is draining its exit handlers.
u64 last_thread_id = 0;
constinit thread_local u64 thread_id = 0;
} // namespace

GuestThreadKeys::GuestThreadKeys()
    : observer_(
          []() noexcept
          {
              GuestExitScope::run_worker_cleanup(thread_exit);
          })
{
    const std::scoped_lock lock(keys_mutex);
    active = this; // run_main already holds the exclusive guest launch scope.
}

GuestThreadKeys::~GuestThreadKeys()
{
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
    for (auto& [id, values] : active->values_)
    {
        values[index] = nullptr;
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
    const auto found = active->values_.find(thread_id);
    return found == active->values_.end() ? nullptr
                                          : const_cast<void*>(found->second[key - first_key]);
}

int GuestThreadKeys::set(u64 key, const void* value) noexcept
{
    const std::scoped_lock lock(keys_mutex);
    if (!allocated(key))
    {
        return darwin_einval;
    }
    auto& threads = active->values_;
    auto found = threads.find(thread_id);
    if (found == threads.end())
    {
        if (!value)
        {
            return 0;
        }
        if (!thread_id)
        {
            if (last_thread_id == std::numeric_limits<u64>::max())
            {
                return darwin_eagain;
            }
            thread_id = ++last_thread_id;
        }
        if (!active->observer_.arm_current_thread())
        {
            return darwin_enomem;
        }
        try
        {
            found = threads.try_emplace(thread_id).first;
        }
        catch (const std::bad_alloc&)
        {
            return darwin_enomem;
        }
    }
    found->second[key - first_key] = value;
    return 0;
}

void GuestThreadKeys::thread_exit() noexcept
{
    std::unique_lock lock(keys_mutex);
    auto& scope = *active; // The resident observer pins this scope for the entire drain.
    const auto found = scope.values_.find(thread_id);
    if (found == scope.values_.end())
    {
        return;
    }
    auto& values = found->second;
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
    scope.values_.erase(found);
}

} // namespace logic_compat::runtime
