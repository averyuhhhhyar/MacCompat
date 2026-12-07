// SPDX-License-Identifier: GPL-3.0-or-later
#include "intel_tlv_storage.hpp"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <system_error>

namespace logic_compat::macho::detail
{
namespace
{

// Either endpoint can retire a block. Both indexes change under the same lock.
constinit std::mutex membership_mutex;
constinit thread_local bool thread_blocks_retired = false;

struct FreeBlock
{
    void operator()(std::byte* block) const noexcept
    {
        std::free(block);
    }
};

} // namespace

struct IntelTlvStorage::ThreadBlocks
{
    std::map<IntelTlvStorage*, std::unique_ptr<std::byte, FreeBlock>> blocks;
    // Only the owner uses cached_base. Image teardown invalidates the tag under membership_mutex.
    std::atomic<IntelTlvStorage*> cached_image = nullptr;
    std::byte* cached_base = nullptr;

    static void destroy(void* thread) noexcept
    {
        thread_blocks_retired = true;
        delete static_cast<ThreadBlocks*>(thread);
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

    static ThreadBlocks& current(pthread_key_t key)
    {
        auto* thread = static_cast<ThreadBlocks*>(::pthread_getspecific(key));
        if (!thread)
        {
            if (thread_blocks_retired)
            {
                std::abort();
            }
            thread = new ThreadBlocks;
            if (::pthread_setspecific(key, thread) != 0)
            {
                std::abort();
            }
        }
        return *thread;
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
    auto& thread = ThreadBlocks::current(thread_key_);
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

} // namespace logic_compat::macho::detail
