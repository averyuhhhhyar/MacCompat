// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/numeric_locale.hpp>

#include <gtest/gtest.h>

#include <cerrno>
#include <limits>
#include <thread>

namespace
{
using namespace logic_compat::darwin;

constexpr LocaleHandle global = std::numeric_limits<LocaleHandle>::max();
constexpr LocaleHandle unknown = global - 1;

TEST(DarwinLocale, AllocatedLocalesAreIndependentAndExpireWithTheirLaunch)
{
    EXPECT_EQ(create_numeric_locale(0x3f, "C", 0), 0U);
    LocaleHandle expired;
    {
        const NumericLocaleScope scope;
        const auto base = create_numeric_locale(0x3f, "C", unknown);
        ASSERT_NE(base, 0U);
        expired = create_numeric_locale(2, "POSIX", base);
        ASSERT_NE(expired, 0U);
        EXPECT_NE(base, expired);
        EXPECT_EQ(free_numeric_locale(base), 0);
        EXPECT_EQ(create_numeric_locale(2, nullptr, base), 0U);
        EXPECT_EQ(*logic_compat_darwin_error(), 22);
        EXPECT_EQ(multibyte_max_length(expired), 1);
    }
    const NumericLocaleScope next;
    const auto live = create_numeric_locale(0, nullptr, global);
    ASSERT_NE(live, 0U);
    EXPECT_NE(live, expired);
    EXPECT_EQ(lowercase_rune('A', expired), -1);
    EXPECT_EQ(free_numeric_locale(expired), -1);
    EXPECT_EQ(uppercase_rune('a', live), 'A');
    EXPECT_EQ(free_numeric_locale(live), 0);
}

TEST(DarwinLocale, HostAndGuestErrnoStaySeparateAcrossThreads)
{
    const NumericLocaleScope scope;
    *logic_compat_darwin_error() = 73;
    const auto shared = create_numeric_locale(0x3f, "C", 0);
    ASSERT_NE(shared, 0U);
    std::thread worker(
        [shared]
        {
            *logic_compat_darwin_error() = 71;
            errno = ECHILD;
            const auto width = multibyte_max_length(shared);
            const auto mapped = lowercase_rune('A', shared);
            const auto negative = uppercase_rune(-17, unknown);
            const auto success_error = *logic_compat_darwin_error();
            const auto invalid = uppercase_rune(256, unknown);
            const auto failure_error = *logic_compat_darwin_error();
            const auto freed = free_numeric_locale(shared);
            const auto host_error = errno;
            EXPECT_EQ(width, 1);
            EXPECT_EQ(mapped, 'a');
            EXPECT_EQ(negative, -17);
            EXPECT_EQ(success_error, 71);
            EXPECT_EQ(invalid, -1);
            EXPECT_EQ(failure_error, 22);
            EXPECT_EQ(freed, 0);
            EXPECT_EQ(host_error, ECHILD);
        });
    worker.join();
    EXPECT_EQ(*logic_compat_darwin_error(), 73);
    EXPECT_EQ(multibyte_max_length(shared), 0);
    EXPECT_EQ(*logic_compat_darwin_error(), 22);
}
} // namespace
