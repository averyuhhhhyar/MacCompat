// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/numeric_locale.hpp>

#include <gtest/gtest.h>

#include <barrier>
#include <cerrno>
#include <cfenv>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <limits>
#include <string>
#include <thread>

#include <locale.h>
#include <pmmintrin.h>

namespace
{

using namespace logic_compat::darwin;

constexpr int stale_error = 79;
constexpr LocaleHandle global = std::numeric_limits<LocaleHandle>::max();

template <typename Parse, typename Float>
void check(Parse parse, const char* text, Float value, int consumed, int error = stale_error)
{
    SCOPED_TRACE(text);
    char* end = nullptr;
    *logic_compat_darwin_error() = stale_error;
    errno = ECHILD;
    const auto actual = parse(text, &end, 0);
    const int host_error = errno;
    EXPECT_EQ(host_error, ECHILD);
    EXPECT_EQ(*logic_compat_darwin_error(), error);
    EXPECT_EQ(actual, value);
    EXPECT_EQ(std::signbit(actual), std::signbit(value));
    EXPECT_EQ(end, text + consumed);
}

TEST(NumericLocale, CLocaleSyntaxAndRange)
{
    const auto verify = [](auto parse)
    {
        check(parse, " \t\f\v\r\n+1.25E2!", 125., 13);
        check(parse, "0X.8p+4tail", 8., 7);
        check(parse, "0x.", 0., 1);
        check(parse, "-0.e-", -0., 3);
        check(parse, "123,45", 123., 3);
        check(parse, "\xc2\xa0-9", 0., 0);
        check(parse, "   -", 0., 0);
        check(parse, "SNAN", 0., 0);
        check(parse, "-InFiNiTy!", -std::numeric_limits<double>::infinity(), 9);
        check(parse, "-1e99999!", -std::numeric_limits<double>::infinity(), 8, 34);
        check(parse, "-1e-99999!", -0., 9, 34);
        check(parse, " -NaN(0xab)", 0., 0, 22);
        check(parse, "nan(incomplete", 0., 0, 22);
        const char nan[] = "-NaN!";
        char* end = nullptr;
        const auto actual = parse(nan, &end, 0);
        EXPECT_TRUE(std::isnan(actual));
        EXPECT_TRUE(std::signbit(actual));
        EXPECT_EQ(end, nan + 4);
        EXPECT_EQ(parse("-.5", nullptr, 0), -0.5);
    };
    verify(parse_locale_float);
    verify(parse_locale_double);
    verify(parse_locale_long_double);
}

TEST(NumericLocale, PrecisionAndGdtoaBoundaries)
{
    check(parse_locale_float, "1.000000059604644775390625!", 1.F, 26);
    check(parse_locale_float, "1.000000059604644775390626", 0x1.000002p+0F, 26);
    check(parse_locale_double, "9007199254740993", 9007199254740992., 16);
    check(parse_locale_long_double, "9007199254740993", 9007199254740993.L, 16);
    check(parse_locale_float, "0x1p-126!", std::numeric_limits<float>::min(), 8);
    check(parse_locale_float, "0x1p-149!", 0.F, 0, 22);
    check(parse_locale_float, "0x1.3p-148!", 0.F, 0, 22);
    check(parse_locale_double, "1e-310", 0., 0, 22);
    const std::string digits = std::string(113, '0') + "1";
    check(parse_locale_double, digits.c_str(), 1., 114);
    check(parse_locale_double, (digits + "0").c_str(), 0., 0, 22);
}

TEST(NumericLocale, DarwinHandlesAreIndependentAndNeverReused)
{
    const NumericLocaleScope scope;
    errno = ECHILD;
    *logic_compat_darwin_error() = stale_error;
    const auto first = create_numeric_locale(0x3f, "C", 0);
    ASSERT_NE(first, 0U);
    const auto copy = create_numeric_locale(0x10, nullptr, first);
    ASSERT_NE(copy, 0U);
    EXPECT_NE(first, copy);
    EXPECT_EQ(parse_locale_double("1.25", nullptr, first), 1.25);
    EXPECT_EQ(free_numeric_locale(first), 0);
    const auto replacement = create_numeric_locale(0x3f, "POSIX", first); // base ignored
    ASSERT_NE(replacement, 0U);
    EXPECT_NE(replacement, first);
    EXPECT_EQ(parse_locale_float("1.5", nullptr, copy), 1.5F);
    EXPECT_EQ(free_numeric_locale(copy), 0);
    EXPECT_EQ(free_numeric_locale(replacement), 0);
    EXPECT_EQ(errno, ECHILD);
    EXPECT_EQ(*logic_compat_darwin_error(), stale_error);

    const char number[] = "17";
    char* end = nullptr;
    EXPECT_EQ(parse_locale_double(number, &end, first), 0.);
    EXPECT_EQ(end, number);
    EXPECT_EQ(*logic_compat_darwin_error(), 22);
    for (const auto invalid : {first, global, LocaleHandle{0}, global - 1})
    {
        *logic_compat_darwin_error() = stale_error;
        EXPECT_EQ(free_numeric_locale(invalid), -1);
        EXPECT_EQ(*logic_compat_darwin_error(), 22);
    }
    EXPECT_EQ(create_numeric_locale(0x10, "C", first), 0U);
    EXPECT_EQ(create_numeric_locale(0x40, "C", 0), 0U);
    EXPECT_EQ(create_numeric_locale(0x3f, "", 0), 0U);
    EXPECT_EQ(create_numeric_locale(0x3f, "en_US.UTF-8", 0), 0U);
    EXPECT_EQ(parse_locale_double(nullptr, &end, 0), 0.);
    EXPECT_EQ(end, nullptr);
}

TEST(NumericLocale, UnreleasedHandleExpiresAtEndOfGuestLaunch)
{
    LocaleHandle abandoned;
    {
        const NumericLocaleScope first_launch;
        abandoned = create_numeric_locale(0x3f, "C", 0);
        ASSERT_NE(abandoned, 0U);
    }
    EXPECT_EQ(create_numeric_locale(0x3f, "C", 0), 0U);
    const NumericLocaleScope next_launch;
    const auto current = create_numeric_locale(0x3f, "C", 0);
    ASSERT_NE(current, 0U);
    EXPECT_NE(current, abandoned);
    EXPECT_EQ(parse_locale_float("1.5", nullptr, abandoned), 0.F);
    EXPECT_EQ(*logic_compat_darwin_error(), 22);
    EXPECT_EQ(free_numeric_locale(abandoned), -1);
    EXPECT_EQ(parse_locale_float("1.5", nullptr, current), 1.5F);
}

TEST(NumericLocale, RejectsIndependentSseRoundingAndDenormalModes)
{
    const auto saved = _mm_getcsr();
    const char tiny[] = "0x1p-149";
    for (const auto mode : {_MM_ROUND_DOWN, _MM_FLUSH_ZERO_ON, _MM_DENORMALS_ZERO_ON})
    {
        char* end = nullptr;
        *logic_compat_darwin_error() = stale_error;
        _mm_setcsr(saved | mode);
        const auto number = parse_locale_float(tiny, &end, 0);
        const auto control = _mm_getcsr();
        _mm_setcsr(saved);
        EXPECT_EQ(number, 0.F);
        EXPECT_EQ(control, saved | mode);
        EXPECT_EQ(end, tiny);
        EXPECT_EQ(*logic_compat_darwin_error(), 22);
    }
}

TEST(NumericLocale, OnlyAcceptedConversionsDeliverFloatingPointExceptions)
{
    EXPECT_EXIT(
        {
            std::feclearexcept(FE_ALL_EXCEPT);
            std::feraiseexcept(FE_DIVBYZERO);
            if (::feenableexcept(FE_UNDERFLOW) < 0)
            {
                std::_Exit(1);
            }
            const char tiny[] = "1e-310";
            char* end = nullptr;
            if (parse_locale_double(tiny, &end, 0) != 0 || end != tiny ||
                *logic_compat_darwin_error() != 22 ||
                std::fetestexcept(FE_ALL_EXCEPT) != FE_DIVBYZERO ||
                (::fegetexcept() & FE_UNDERFLOW) == 0)
            {
                std::_Exit(2);
            }
            const double rounded = parse_locale_double("1.1", nullptr, 0);
            if (rounded != 1.1 || std::fetestexcept(FE_ALL_EXCEPT) != (FE_DIVBYZERO | FE_INEXACT) ||
                (_mm_getcsr() & _MM_EXCEPT_INEXACT) == 0)
            {
                std::_Exit(3);
            }
            std::_Exit(0);
        },
        ::testing::ExitedWithCode(0), "");
}

TEST(NumericLocale, AcceptedInexactConversionTrapsWithOnlySseUnmasked)
{
    EXPECT_EXIT(
        {
            std::signal(SIGFPE,
                        [](int)
                        {
                            std::_Exit(73);
                        });
            std::feclearexcept(FE_ALL_EXCEPT);
            ::fedisableexcept(FE_ALL_EXCEPT);
            _mm_setcsr(_mm_getcsr() & ~_MM_MASK_INEXACT);
            const double rounded = parse_locale_double("1.1", nullptr, 0);
            std::_Exit(rounded == 1.1 ? 1 : 2);
        },
        ::testing::ExitedWithCode(73), "");
}

TEST(NumericLocale, WorkerSharesHandleButNotErrnoRoundingOrCurrentLocale)
{
    const NumericLocaleScope scope;
    const auto shared = create_numeric_locale(0x10, "C", global);
    ASSERT_NE(shared, 0U);
    *logic_compat_darwin_error() = stale_error;
    std::barrier sync(2);
    std::jthread worker(
        [&]
        {
            const locale_t current = ::uselocale(nullptr);
            *logic_compat_darwin_error() = 97;
            EXPECT_EQ(parse_locale_float("-.25", nullptr, shared), -0.25F);
            EXPECT_EQ(*logic_compat_darwin_error(), 97);
            EXPECT_EQ(std::fesetround(FE_DOWNWARD), 0);
            const char number[] = "1.01";
            char* end = nullptr;
            EXPECT_EQ(parse_locale_double(number, &end, shared), 0.);
            EXPECT_EQ(end, number);
            EXPECT_EQ(*logic_compat_darwin_error(), 22);
            sync.arrive_and_wait();
            sync.arrive_and_wait();
            EXPECT_EQ(std::fegetround(), FE_DOWNWARD);
            EXPECT_EQ(std::fesetround(FE_TONEAREST), 0);
            EXPECT_EQ(parse_locale_double(number, &end, shared), 0.);
            EXPECT_EQ(end, number);
            EXPECT_EQ(::uselocale(nullptr), current);
        });
    sync.arrive_and_wait();
    EXPECT_EQ(parse_locale_float("-.25", nullptr, global), -0.25F);
    EXPECT_EQ(free_numeric_locale(shared), 0);
    EXPECT_EQ(*logic_compat_darwin_error(), stale_error);
    sync.arrive_and_wait();
}

} // namespace
