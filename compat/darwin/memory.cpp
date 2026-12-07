// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/memory.hpp>

#include <logic_compat/darwin/io.hpp>

#include <cerrno>
#include <cstdlib>

namespace logic_compat::darwin
{
namespace
{

auto finish_allocation(void* result, int saved_errno) noexcept -> void*
{
    if (!result)
    {
        constexpr int darwin_enomem = 12;
        *logic_compat_darwin_error() = darwin_enomem;
    }
    errno = saved_errno;
    return result;
}

} // namespace

auto allocate(usize size) noexcept -> void*
{
    const int saved_errno = errno;
    return finish_allocation(std::malloc(size), saved_errno);
}

auto allocate_zeroed(usize count, usize size) noexcept -> void*
{
    const int saved_errno = errno;
    return finish_allocation(std::calloc(count, size), saved_errno);
}

auto resize_allocation(void* block, usize size) noexcept -> void*
{
    const int saved_errno = errno;
    // Darwin returns a minimum-sized block where glibc frees and returns null.
    return finish_allocation(std::realloc(block, size != 0 ? size : 1), saved_errno);
}

} // namespace logic_compat::darwin
