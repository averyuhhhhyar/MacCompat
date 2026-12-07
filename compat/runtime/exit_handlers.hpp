// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <condition_variable>
#include <cstddef>
#include <list>

namespace logic_compat::runtime
{

int guest_cxa_atexit(void (*function)(void*), void* argument, void* dso) noexcept;
void guest_cxa_finalize(const void* dso) noexcept;
[[noreturn]] void guest_exit(int status) noexcept;

class GuestExitScope
{
  public:
    GuestExitScope();
    ~GuestExitScope();
    GuestExitScope(const GuestExitScope&) = delete;
    GuestExitScope& operator=(const GuestExitScope&) = delete;
    void stop_worker_admission() noexcept;
    static void run_worker_cleanup(void (*cleanup)() noexcept) noexcept;
    void drain_before_pool_pop() noexcept;
    [[nodiscard]] bool close_if_idle() noexcept;

  private:
    void finish_callback() noexcept;
    friend int guest_cxa_atexit(void (*)(void*), void*, void*) noexcept;
    friend void guest_cxa_finalize(const void*) noexcept;
    enum class Drain
    {
        pending,
        before_pool_pop,
        close
    };
    static void drain(const void* dso, Drain mode) noexcept;

    struct Handler
    {
        void (*function)(void*);
        void* argument;
        void* dso;
    };
    std::list<Handler> pending_;
    std::condition_variable callbacks_finished_;
    std::size_t running_ = 0;
    bool accepting_workers_ = true;
};

} // namespace logic_compat::runtime
