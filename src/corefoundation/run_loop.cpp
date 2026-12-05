// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/corefoundation/run_loop.h>

#include "object_internal.hpp"
#include "string_internal.hpp"

#include <chrono>
#include <cstddef>
#include <new>
#include <thread>
#include <utility>

namespace
{

using logic_compat::cf::detail::from_handle;
using logic_compat::cf::detail::is_default_run_loop_mode;
using logic_compat::cf::detail::Object;
using logic_compat::cf::detail::to_handle;

static_assert(sizeof(MaccompatCFRunLoopSourceContext) == 80);
static_assert(offsetof(MaccompatCFRunLoopSourceContext, perform) == 72);

struct Source final : Object
{
    Source(void* argument, void (*callback)(void*)) : info(argument), perform(callback)
    {
    }
    void* info;
    void (*perform)(void*);
    mutable bool signaled = false;
};

} // namespace

struct MaccompatCFRunLoop
{
    ~MaccompatCFRunLoop()
    {
        if (source)
        {
            source->release();
        }
    }

    const Source* source = nullptr;
    bool running = false;
    bool stopped = false;
};

namespace
{

thread_local MaccompatCFRunLoop current_loop;

} // namespace

MaccompatCFRunLoopRef logic_compat_cf_run_loop_get_current()
{
    return &current_loop;
}

MaccompatCFRunLoopSourceRef
logic_compat_cf_run_loop_source_create(MaccompatCFAllocatorRef allocator, MaccompatCFIndex,
                                       MaccompatCFRunLoopSourceContext* context)
{
    if (allocator || !context || context->version != 0 || !context->perform || context->retain ||
        context->release || context->copy_description || context->equal || context->hash ||
        context->schedule || context->cancel)
    {
        return nullptr;
    }
    return to_handle<MaccompatCFRunLoopSourceRef>(new (std::nothrow)
                                                      Source(context->info, context->perform));
}

void logic_compat_cf_run_loop_add_source(MaccompatCFRunLoopRef loop,
                                         MaccompatCFRunLoopSourceRef source,
                                         MaccompatCFStringRef mode)
{
    if (loop == &current_loop && !loop->source && source && is_default_run_loop_mode(mode))
    {
        loop->source = from_handle<Source>(source);
        loop->source->retain();
    }
}

void logic_compat_cf_run_loop_remove_source(MaccompatCFRunLoopRef loop,
                                            MaccompatCFRunLoopSourceRef source,
                                            MaccompatCFStringRef mode)
{
    if (loop == &current_loop && source && loop->source == from_handle<Source>(source) &&
        is_default_run_loop_mode(mode))
    {
        std::exchange(loop->source, nullptr)->release();
    }
}

void logic_compat_cf_run_loop_source_signal(MaccompatCFRunLoopSourceRef source)
{
    if (source)
    {
        from_handle<Source>(source)->signaled = true;
    }
}

void logic_compat_cf_run_loop_stop(MaccompatCFRunLoopRef loop)
{
    if (loop == &current_loop && loop->running)
    {
        loop->stopped = true;
    }
}

int logic_compat_cf_run_loop_run_in_mode(MaccompatCFStringRef mode, double seconds,
                                         unsigned char return_after_source)
{
    using Clock = std::chrono::steady_clock;
    auto& loop = current_loop;
    if (loop.running || !loop.source || !(seconds >= 0 && seconds <= 1.0) ||
        !is_default_run_loop_mode(mode))
    {
        return MACCOMPAT_CF_RUN_LOOP_FINISHED;
    }
    const auto deadline = Clock::now() + std::chrono::duration_cast<Clock::duration>(
                                             std::chrono::duration<double>(seconds));
    loop.running = true;
    loop.stopped = false;
    int result = MACCOMPAT_CF_RUN_LOOP_FINISHED;
    do
    {
        const auto* source = loop.source;
        if (std::exchange(source->signaled, false))
        {
            // The callback may remove itself and release the caller's reference.
            source->retain();
            source->perform(source->info);
            source->release();
            if (return_after_source)
            {
                result = MACCOMPAT_CF_RUN_LOOP_HANDLED_SOURCE;
                break;
            }
        }
        if (Clock::now() >= deadline)
        {
            result = MACCOMPAT_CF_RUN_LOOP_TIMED_OUT;
            break;
        }
        if (loop.stopped)
        {
            result = MACCOMPAT_CF_RUN_LOOP_STOPPED;
            break;
        }
        if (loop.source && !loop.source->signaled)
        {
            std::this_thread::sleep_until(deadline);
        }
    } while (loop.source);
    loop.running = false;
    return result;
}
