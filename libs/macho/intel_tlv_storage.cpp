// SPDX-License-Identifier: GPL-3.0-or-later
#include "intel_tlv_storage.hpp"

#include <logic_compat/macho/thread_exit.hpp>

#include <algorithm>
#include <array>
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
#include <utility>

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
    active,
    in_observer,
    late_tlv,
    tlv_retired
};
constinit thread_local CleanupPhase cleanup_phase = CleanupPhase::active;
constinit thread_local u64 armed_epoch = 0;
constinit thread_local detail::ThreadBlocks* thread_blocks = nullptr;
// After observer-only cleanup, another native destructor can still need TLV. There may
// be no later destructor pass. These bytes belong to native TLS and need no callback.
struct LateStorage
{
    struct Entry
    {
        u64 image_id;
        usize base;
    };

    static constexpr usize capacity = 4096;
    static constexpr usize max_alignment = 4096;

    // The budget starts at the first page boundary, so layout does not depend on where
    // the native TLS block happens to sit.
    std::array<std::byte, capacity + max_alignment - 1> bytes;
    std::array<Entry, 8> images;
    usize used;
    usize count;

    std::byte* base(u64 id, usize alignment, usize prefix,
                    std::span<const std::byte> source) noexcept
    {
        auto* origin = bytes.data() + (-reinterpret_cast<uptr>(bytes.data()) & (max_alignment - 1));
        for (const auto& entry : std::span(images).first(count))
        {
            if (entry.image_id == id)
            {
                return origin + entry.base;
            }
        }
        if (alignment > max_alignment || count == images.size())
        {
            std::abort();
        }
        const usize padding = (prefix - used) & (alignment - 1);
        const usize remaining = capacity - used;
        if (padding > remaining || source.size() > remaining - padding)
        {
            std::abort();
        }
        const usize start = used + padding;
        used = start + source.size();
        images[count++] = {id, start};
        return static_cast<std::byte*>(std::memcpy(origin + start, source.data(), source.size()));
    }
};
constinit thread_local LateStorage late_storage{};
u64 last_late_image_id = 0;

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

    static void notify_observer() noexcept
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

    static void retire() noexcept
    {
        cleanup_phase = CleanupPhase::tlv_retired;
        delete std::exchange(thread_blocks, nullptr);
    }

    static void destroy(void*) noexcept
    {
        cleanup_phase = CleanupPhase::in_observer;
        notify_observer();
        if (thread_blocks)
        {
            // Allocation is sticky even if the last image detached during the callback.
            retire();
            return;
        }
        cleanup_phase = CleanupPhase::late_tlv;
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
        if (thread_blocks || cleanup_phase == CleanupPhase::tlv_retired)
        {
            return thread_blocks;
        }
        if (cleanup_phase == CleanupPhase::active &&
            ::pthread_setspecific(key, &cleanup_phase) != 0)
        {
            return nullptr;
        }
        thread_blocks = new ThreadBlocks;
        return thread_blocks;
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
    if (cleanup_phase == CleanupPhase::late_tlv)
    {
        const std::scoped_lock lock(membership_mutex);
        if (!late_id_)
        {
            // A new image can reuse a descriptor address before this native thread exits.
            if (last_late_image_id == std::numeric_limits<u64>::max())
            {
                std::abort();
            }
            late_id_ = ++last_late_image_id;
        }
        return late_storage.base(late_id_, alignment_, prefix_size_, template_) + offset;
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
    if (cleanup_phase == CleanupPhase::in_observer)
    {
        return true;
    }
    if (cleanup_phase != CleanupPhase::active)
    {
        return false;
    }
    // A first arm can itself occur in the final native destructor pass. Leave only a marker.
    if (::pthread_setspecific(detail::ThreadBlocks::exit_key(), &cleanup_phase) != 0)
    {
        return false;
    }
    armed_epoch = observer_epoch;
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
