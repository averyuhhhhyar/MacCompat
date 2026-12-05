// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/runtime.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace
{

struct Boundary
{
    void* token;
    std::size_t first_object;
};

struct PoolStack
{
    std::array<Boundary, 64> boundaries;
    std::array<MaccompatObject, 1024> objects;
    std::size_t depth;
    std::size_t count;
    std::size_t protected_depth;
};

constinit thread_local PoolStack stack{};
constinit std::atomic<std::uintptr_t> next_token{1};

[[noreturn]] void pool_error(const char* reason)
{
    std::fprintf(stderr, "Objective-C autorelease pool: %s\n", reason);
    std::abort();
}

void release_object(MaccompatObject object) noexcept
{
    const auto selector = logic_compat_objc_selector("release");
    const auto imp = logic_compat_objc_lookup_typed_imp(object, selector, "v16@0:8");
    if (!imp)
    {
        pool_error("missing -release with encoding v16@0:8");
    }
    using ReleaseMethod = void (*)(MaccompatObject, MaccompatSelector);
    reinterpret_cast<ReleaseMethod>(imp)(object, selector);
}

} // namespace

void* logic_compat_objc_pool_push(void)
{
    if (stack.depth == stack.boundaries.size())
    {
        pool_error("boundary capacity exhausted");
    }
    // A TLS slot address could identify a later pool after pop or thread exit.
    // Issue unique, never-dereferenced tokens in the low canonical x86_64 range.
    const auto id = next_token.fetch_add(1, std::memory_order_relaxed);
    if (id >= (std::uintptr_t{1} << 47))
    {
        pool_error("process token space exhausted");
    }
    auto* token =
        reinterpret_cast<void*>(id); // NOLINT(performance-no-int-to-ptr): opaque ABI token
    stack.boundaries[stack.depth++] = {token, stack.count};
    return token;
}

void logic_compat_objc_pool_pop(void* token)
{
    auto target_depth = stack.depth;
    while (target_depth > stack.protected_depth &&
           stack.boundaries[target_depth - 1].token != token)
    {
        --target_depth;
    }
    if (target_depth == stack.protected_depth)
    {
        pool_error("invalid token or pop across a release callback");
    }

    const auto previous_protection = stack.protected_depth;
    while (stack.depth >= target_depth)
    {
        stack.protected_depth = stack.depth;
        const auto first_object = stack.boundaries[stack.depth - 1].first_object;
        while (stack.count > first_object)
        {
            release_object(std::exchange(stack.objects[--stack.count], nullptr));
            if (stack.depth != stack.protected_depth)
            {
                pool_error("release callback left a pool open");
            }
        }
        --stack.depth;
    }
    stack.protected_depth = previous_protection;
}

MaccompatObject logic_compat_objc_autorelease(MaccompatObject object)
{
    if (object)
    {
        if (!stack.depth)
        {
            pool_error("non-nil autorelease without a pool");
        }
        if (stack.count == stack.objects.size())
        {
            pool_error("pending release capacity exhausted");
        }
        stack.objects[stack.count++] = object;
    }
    return object;
}
