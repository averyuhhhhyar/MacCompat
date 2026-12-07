// SPDX-License-Identifier: GPL-3.0-or-later
#include "exit_handlers.hpp"

#include <algorithm>
#include <cstdlib>
#include <mutex>
#include <new>

namespace logic_compat::runtime
{
namespace
{
constinit std::mutex handlers_mutex;
GuestExitScope* active_scope = nullptr;
bool host_exit_hook = false;

void host_finalize() noexcept
{
    {
        const std::scoped_lock lock(handlers_mutex);
        host_exit_hook = false;
    }
    guest_cxa_finalize(nullptr);
}
} // namespace

GuestExitScope::GuestExitScope()
{
    const std::scoped_lock lock(handlers_mutex);
    // run_main acquired the exclusive guest process scope before reaching here.
    if (active_scope)
    {
        std::terminate();
    }
    active_scope = this;
}

GuestExitScope::~GuestExitScope()
{
    drain(nullptr, Drain::close);
}

void GuestExitScope::stop_worker_admission() noexcept
{
    const std::scoped_lock lock(handlers_mutex);
    accepting_workers_ = false;
}

void GuestExitScope::run_worker_cleanup(void (*cleanup)() noexcept) noexcept
{
    std::unique_lock lock(handlers_mutex);
    auto* scope = active_scope;
    if (!scope || !scope->accepting_workers_)
    {
        return;
    }
    // A key destructor may need a pending process handler, or enqueue a new one and wait for it.
    ++scope->running_;
    lock.unlock();
    cleanup();
    lock.lock();
    scope->finish_callback();
}

void GuestExitScope::finish_callback() noexcept
{
    if (--running_ == 0)
    {
        callbacks_finished_.notify_all();
    }
}

void GuestExitScope::drain_before_pool_pop() noexcept
{
    drain(nullptr, Drain::before_pool_pop);
}

bool GuestExitScope::close_if_idle() noexcept
{
    const std::scoped_lock lock(handlers_mutex);
    if (!pending_.empty() || running_ != 0)
    {
        return false;
    }
    active_scope = nullptr;
    return true;
}

int guest_cxa_atexit(void (*function)(void*), void* argument, void* dso) noexcept
{
    const std::scoped_lock lock(handlers_mutex);
    if (!active_scope || !function)
    {
        return -1;
    }
    // GNUstep can call host exit without returning to the launcher. Never enqueue
    // a guest address with the host: the graph may be gone by a later host exit.
    if (!host_exit_hook)
    {
        if (std::atexit(host_finalize) != 0)
        {
            return -1;
        }
        host_exit_hook = true;
    }
    try
    {
        active_scope->pending_.push_front({function, argument, dso});
        if (active_scope->running_ != 0)
        {
            active_scope->callbacks_finished_.notify_one();
        }
        return 0;
    }
    catch (const std::bad_alloc&)
    {
        return -1;
    }
}

void GuestExitScope::drain(const void* dso, Drain mode) noexcept
{
    std::unique_lock lock(handlers_mutex);
    auto* scope = active_scope;
    if (!scope)
    {
        return;
    }
    for (;;)
    {
        auto& pending = scope->pending_;
        const auto next = dso ? std::ranges::find(pending, dso, &Handler::dso) : pending.begin();
        if (next == pending.end())
        {
            if (mode != Drain::pending && scope->running_ != 0)
            {
                scope->callbacks_finished_.wait(lock,
                                                [&]
                                                {
                                                    return !pending.empty() || scope->running_ == 0;
                                                });
                continue;
            }
            if (mode == Drain::close)
            {
                active_scope = nullptr;
            }
            return;
        }
        const auto handler = *next;
        pending.erase(next);
        ++scope->running_;
        lock.unlock();
        handler.function(handler.argument);
        lock.lock();
        scope->finish_callback();
    }
}

void guest_cxa_finalize(const void* dso) noexcept
{
    GuestExitScope::drain(dso, GuestExitScope::Drain::pending);
}

void guest_exit(int status) noexcept
{
    guest_cxa_finalize(nullptr);
    std::exit(status);
}

} // namespace logic_compat::runtime
