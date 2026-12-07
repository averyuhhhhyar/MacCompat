// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <condition_variable>

namespace logic_compat::macho
{
namespace detail
{
struct ThreadBlocks;
}

// One active observer per process, with a non-null callback. An armed thread calls back once
// on native thread exit if still observed, after C++ TLS destructors and before TLV retirement.
class ThreadExitObserver
{
  public:
    explicit ThreadExitObserver(void (*callback)() noexcept);
    ~ThreadExitObserver();

    ThreadExitObserver(const ThreadExitObserver&) = delete;
    ThreadExitObserver& operator=(const ThreadExitObserver&) = delete;

    // True if already closed or successfully armed. An active observer cannot arm after the
    // thread's exit hook has finished or if the host exit key is unavailable. Rearming inside
    // the callback is allowed and does not schedule a second call. A first arm from another
    // native destructor after this hook's slot on the final pass succeeds without dispatch:
    // guest destructors are then missed and their key bookkeeping lasts until launch close.
    [[nodiscard]] bool arm_current_thread() noexcept;

    // Disarm and wait for admitted callbacks. Do not close from inside the callback.
    void close() noexcept;

  private:
    friend struct detail::ThreadBlocks;
    void (*callback_)() noexcept;
    usize running_ = 0;
    std::condition_variable callbacks_finished_;
};
} // namespace logic_compat::macho
