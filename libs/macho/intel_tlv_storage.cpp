// SPDX-License-Identifier: GPL-3.0-or-later
#include "intel_tlv_storage.hpp"

#include <logic_compat/macho/thread_exit.hpp>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <system_error>

namespace logic_compat::macho
{
namespace
{

constinit std::mutex observer_mutex;
ThreadExitObserver* active_observer = nullptr;
u64 observer_epoch = 0;

// Either endpoint can retire a block. Both indexes change under the same lock.
constinit std::mutex membership_mutex;
enum class CleanupPhase
{
    observer_allowed,
    observer_finished,
    tlv_retired
};
constinit thread_local CleanupPhase cleanup_phase = CleanupPhase::observer_allowed;
constinit thread_local detail::ThreadBlocks* exiting_blocks = nullptr;

struct FreeBlock
{
    void operator()(std::byte* block) const noexcept
    {
        std::free(block);
    }
};

} // namespace

namespace detail
{

struct ThreadBlocks
{
    std::map<IntelTlvStorage*, std::unique_ptr<std::byte, FreeBlock>> blocks;
    // Only the owner uses cached_base. Image teardown invalidates the tag under membership_mutex.
    std::atomic<IntelTlvStorage*> cached_image = nullptr;
    std::byte* cached_base = nullptr;
    u64 armed_epoch = 0;
    bool allocated_tlv = false; // Remains true even after the last image detaches.

    void notify_observer() const noexcept
    {
        if (!armed_epoch)
        {
            return;
        }
        std::unique_lock lock(observer_mutex);
        auto* observer = active_observer;
        if (armed_epoch != observer_epoch || !observer || !observer->callback_)
        {
            return;
        }
        const auto callback = observer->callback_;
        ++observer->running_;
        lock.unlock();
        callback();
        lock.lock();
        if (--observer->running_ == 0)
        {
            observer->callbacks_finished_.notify_all();
        }
    }

    static void destroy(void* thread) noexcept
    {
        // pthread has cleared the key. Recursive TLV access or arming must use these same blocks.
        auto* blocks = static_cast<ThreadBlocks*>(thread);
        exiting_blocks = blocks;
        blocks->notify_observer();
        exiting_blocks = nullptr;
        cleanup_phase =
            blocks->allocated_tlv ? CleanupPhase::tlv_retired : CleanupPhase::observer_finished;
        delete blocks;
    }

    static pthread_key_t exit_key()
    {
        // On glibc, the key destructor runs after C++ TLS destructors that may use a live image.
        static const pthread_key_t key = []
        {
            pthread_key_t created;
            if (const int error = ::pthread_key_create(&created, destroy); error != 0)
            {
                throw std::system_error(error, std::generic_category(),
                                        "pthread_key_create for Intel TLV storage");
            }
            return created;
        }();
        return key;
    }

    static ThreadBlocks* current(pthread_key_t key)
    {
        if (auto* thread = static_cast<ThreadBlocks*>(::pthread_getspecific(key)))
        {
            return thread;
        }
        if (exiting_blocks || cleanup_phase == CleanupPhase::tlv_retired)
        {
            return exiting_blocks;
        }
        auto thread = std::make_unique<ThreadBlocks>();
        if (::pthread_setspecific(key, thread.get()) != 0)
        {
            return nullptr;
        }
        return thread.release();
    }

    ~ThreadBlocks()
    {
        const std::scoped_lock lock(membership_mutex);
        for (const auto& [image, block] : blocks)
        {
            image->threads_.erase(this);
        }
    }
};

IntelTlvStorage::IntelTlvStorage(std::span<const std::byte> fixed_template, usize alignment)
    : thread_key_(ThreadBlocks::exit_key()), alignment_(std::max(alignment, sizeof(void*)))
{
    if (!std::has_single_bit(alignment))
    {
        throw std::invalid_argument("Intel TLV alignment must be a power of two");
    }
    // A later section can require stricter alignment than the first byte of the template.
    prefix_size_ = reinterpret_cast<uptr>(fixed_template.data()) % alignment;
    if (fixed_template.size() > std::numeric_limits<usize>::max() - prefix_size_)
    {
        throw std::length_error("Intel TLV allocation size overflow");
    }
    template_.assign(fixed_template.begin(), fixed_template.end());
}

IntelTlvStorage::~IntelTlvStorage()
{
    const std::scoped_lock lock(membership_mutex);
    for (auto* thread : threads_)
    {
        if (thread->cached_image.load() == this)
        {
            // Invalidate before the descriptor key (this object's address) can be reused.
            thread->cached_image.store(nullptr);
        }
        thread->blocks.erase(this);
    }
}

void* IntelTlvStorage::address(usize offset) noexcept
try
{
    if (offset >= template_.size())
    {
        std::abort();
    }
    auto* current = ThreadBlocks::current(thread_key_);
    if (!current)
    {
        std::abort();
    }
    auto& thread = *current;
    if (thread.cached_image.load() == this)
    {
        return thread.cached_base + offset;
    }

    const std::scoped_lock lock(membership_mutex);
    const auto [entry, inserted] = thread.blocks.try_emplace(this);
    if (inserted)
    {
        void* base = nullptr;
        if (::posix_memalign(&base, alignment_, prefix_size_ + template_.size()) != 0)
        {
            std::abort();
        }
        entry->second.reset(static_cast<std::byte*>(base));
        std::memcpy(entry->second.get() + prefix_size_, template_.data(), template_.size());
        threads_.insert(&thread);
        thread.allocated_tlv = true;
    }
    thread.cached_base = entry->second.get() + prefix_size_;
    thread.cached_image.store(this);
    return thread.cached_base + offset;
}
catch (...)
{
    std::abort();
}

} // namespace detail

ThreadExitObserver::ThreadExitObserver(void (*callback)() noexcept) : callback_(callback)
{
    const std::scoped_lock lock(observer_mutex);
    if (!callback || active_observer || observer_epoch == std::numeric_limits<u64>::max())
    {
        std::terminate();
    }
    ++observer_epoch;
    active_observer = this;
}

ThreadExitObserver::~ThreadExitObserver()
{
    close();
}

bool ThreadExitObserver::arm_current_thread() noexcept
try
{
    const std::scoped_lock lock(observer_mutex);
    if (!callback_)
    {
        return true;
    }
    if (cleanup_phase != CleanupPhase::observer_allowed)
    {
        return false;
    }
    auto* thread = detail::ThreadBlocks::current(detail::ThreadBlocks::exit_key());
    if (!thread)
    {
        return false;
    }
    thread->armed_epoch = observer_epoch;
    return true;
}
catch (...)
{
    return false;
}

void ThreadExitObserver::close() noexcept
{
    std::unique_lock lock(observer_mutex);
    callback_ = nullptr;
    callbacks_finished_.wait(lock,
                             [this]
                             {
                                 return running_ == 0;
                             });
    if (active_observer == this)
    {
        active_observer = nullptr;
    }
}

} // namespace logic_compat::macho
