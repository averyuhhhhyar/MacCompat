// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/thread_exit.hpp>
#include <logic_compat/types.hpp>

#include <array>
#include <map>

namespace logic_compat::runtime
{

using KeyDestructor = void (*)(void*);

class GuestThreadKeys
{
  public:
    GuestThreadKeys();
    ~GuestThreadKeys();
    GuestThreadKeys(const GuestThreadKeys&) = delete;
    GuestThreadKeys& operator=(const GuestThreadKeys&) = delete;

    // Stop admission and finish worker callbacks before process destructors run.
    void stop_thread_exits() noexcept;

    static int create(u64* key, KeyDestructor destructor) noexcept;
    static int remove(u64 key) noexcept;
    static void* get(u64 key) noexcept;
    static int set(u64 key, const void* value) noexcept;

  private:
    static void thread_exit() noexcept;
    static bool allocated(u64 key) noexcept;

    struct Slot
    {
        bool allocated = false;
        KeyDestructor destructor = nullptr;
    };
    static constexpr u64 first_key = 256;
    std::array<Slot, 512> keys_{};
    using Values = std::array<const void*, 512>;
    std::map<u64, Values> values_;
    macho::ThreadExitObserver observer_;
};

} // namespace logic_compat::runtime
