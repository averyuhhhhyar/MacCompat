// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/libutil/expand_number.hpp>

#include <cerrno>
#include <utility>

#include <gtest/gtest.h>

namespace
{

TEST(ExpandNumber, LeavesHostAndGuestErrnoUntouchedOnSuccess)
{
    unsigned long long output = 0;
    auto* guest_errno = logic_compat_darwin_error();
    *guest_errno = 34;
    errno = EACCES;
    const int result = logic_compat::libutil::expand_number("\t+0XffKbytes", &output);
    const int host_errno = errno;
    EXPECT_EQ(result, 0);
    EXPECT_EQ(output, 261120ULL);
    EXPECT_EQ(*guest_errno, 34);
    EXPECT_EQ(host_errno, EACCES);
}

TEST(ExpandNumber, LeavesOutputAndHostErrnoUntouchedOnFailure)
{
    for (const auto& [text, error] :
         {std::pair{"-1K", 34}, {"18446744073709551616?", 34}, {"08", 22}, {"k", 22}, {"0x", 22}})
    {
        SCOPED_TRACE(text);
        unsigned long long output = 93;
        auto* guest_errno = logic_compat_darwin_error();
        *guest_errno = 7;
        errno = EACCES;
        const int result = logic_compat::libutil::expand_number(text, &output);
        const int host_errno = errno;
        EXPECT_EQ(result, -1);
        EXPECT_EQ(output, 93ULL);
        EXPECT_EQ(*guest_errno, error);
        EXPECT_EQ(host_errno, EACCES);
    }
}

} // namespace
