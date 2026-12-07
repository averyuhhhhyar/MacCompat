// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/thread_exit.hpp>
#include <logic_compat/types.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <map>
#include <string_view>
#include <sys/types.h>

namespace logic_compat::runtime
{

using KeyDestructor = void (*)(void*);

namespace nptl
{
// A successful null word means the kernel retires the robust registration before join.
auto initial_join_word(std::string_view libc_version, const u32* registered) noexcept
    -> std::expected<const u32*, int>;
} // namespace nptl

class GuestThreadKeys
{
  public:
    GuestThreadKeys();
    ~GuestThreadKeys();
    GuestThreadKeys(const GuestThreadKeys&) = delete;
    GuestThreadKeys& operator=(const GuestThreadKeys&) = delete;

    static int create(u64* key, KeyDestructor destructor) noexcept;
    static int init_reserved(int key, KeyDestructor destructor) noexcept;
    static int remove(u64 key) noexcept;
    static void* get(u64 key) noexcept;
    static int set(u64 key, const void* value) noexcept;

    [[nodiscard]] static bool identity_available() noexcept;
    static void* self() noexcept;
    static u32 mach_thread(const void* pthread) noexcept;
    static void* from_mach_thread(u32 name) noexcept;

  private:
    static void thread_exit() noexcept;
    static void drain_values() noexcept;
    static bool usable(u64 key) noexcept;

    struct Slot
    {
        bool allocated = false;
        KeyDestructor destructor = nullptr;
    };
    static constexpr u64 first_key = 256;
    static constexpr int swift_runtime_key = 100;
    std::array<Slot, 512> keys_{};
    Slot swift_slot_{};

    // Intel LP64: darling-libpthread a19a89d, _pthread_types.h, types_internal.h and
    // tsd_private.h. The rest of the guest pthread is opaque.
    struct CleanupHandler;
    struct alignas(16) Pthread
    {
        long signature = reinterpret_cast<long>(this); // Darling's zero munge token case.
        CleanupHandler* cleanup_stack = nullptr;
        std::array<std::byte, 208> reserved{};
        Pthread* self = this;
        std::array<std::byte, 16> reserved_slots{};
        u32 name{};
        std::array<std::byte, 4> slot_padding{};
        std::array<const void*, 252> reserved_tsd{};
        std::array<const void*, 512> values{};
        std::array<std::byte, 8192 - (224 + 768 * sizeof(void*))> opaque{};

        void validate_signature() const noexcept;
        auto value(u64 key) noexcept -> const void*&;
    };
    static_assert(sizeof(long) == 8 && sizeof(void*) == 8 && sizeof(Pthread) == 8192);
    static_assert(offsetof(Pthread, signature) == 0 && offsetof(Pthread, cleanup_stack) == 8);
    static_assert(offsetof(Pthread, self) == 224 && offsetof(Pthread, name) == 248);
    static_assert(offsetof(Pthread, reserved_tsd) == 224 + 4 * sizeof(void*));
    static_assert(offsetof(Pthread, values) == 224 + first_key * sizeof(void*));
    enum class LivenessCheck
    {
        reclaim,
        resolve
    };
    struct Thread
    {
        Pthread pthread;
        pid_t owner_tid = 0;
        void* owner_robust_head = nullptr;
        u32* owner_tls_name = nullptr;
        const u32* owner_clear_word = nullptr;
        bool keys_armed = false;

        Thread() = default;
        Thread(const Thread&) = delete;
        Thread& operator=(const Thread&) = delete;
        bool published() const noexcept
        {
            return owner_tid != 0;
        }
        std::expected<bool, int> matches_nptl_owner(pid_t tid, u32 registered_name) const noexcept;
        bool exited(u32 registered_name, LivenessCheck check) const noexcept;
        void publish_identity() noexcept;
    };
    enum class Registration
    {
        keys,
        identity
    };
    using Threads = std::map<u32, Thread>;
    auto ensure_current(Registration use) noexcept -> std::expected<Pthread*, int>;
    Pthread* live_pthread(Threads::iterator entry) noexcept;
    Threads threads_;
    bool closing_ = false;
    macho::ThreadExitObserver observer_;
};

} // namespace logic_compat::runtime
