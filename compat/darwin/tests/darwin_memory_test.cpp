// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/memory.hpp>

#include <cerrno>
#include <cstdlib>
#include <gtest/gtest.h>

namespace
{

TEST(DarwinAllocation, PreservesHostErrnoAcrossAllocationFailures)
{
    namespace darwin = logic_compat::darwin;
    constexpr usize impossible = usize{1} << 60;
    auto* const guest_errno = logic_compat_darwin_error();
    const int original_guest_errno = *guest_errno;
    const int original_errno = errno;
    const auto check_failure = [&](auto request, auto... arguments)
    {
        *guest_errno = 123;
        errno = EAGAIN;
        auto* const result = request(arguments...);
        const int host_error = errno;
        EXPECT_EQ(result, nullptr);
        EXPECT_EQ(host_error, EAGAIN);
        EXPECT_EQ(*guest_errno, 12);
        std::free(result);
    };
    check_failure(darwin::allocate, impossible);
    check_failure(darwin::allocate_zeroed, impossible, 16);
    check_failure(darwin::resize_allocation, nullptr, impossible);
    *guest_errno = original_guest_errno;
    errno = original_errno;
}

} // namespace
