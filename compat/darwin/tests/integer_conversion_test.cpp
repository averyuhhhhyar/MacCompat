// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/integer_conversion.hpp>
#include <logic_compat/darwin/io.hpp>

#include <gtest/gtest.h>

#include <cerrno>
#include <cstddef>
#include <limits>

namespace
{
using namespace logic_compat::darwin;

constexpr int preserved_errno = 77;
constexpr int darwin_einval = 22;
constexpr int darwin_erange = 34;

template <typename Integer, typename Char, typename Expected>
void check(Integer (*parse)(const Char*, Char**, int) noexcept, const Char* input, int base,
           Expected expected, std::ptrdiff_t consumed, int expected_errno = preserved_errno)
{
    SCOPED_TRACE(::testing::Message() << "input: " << input << ", base: " << base);
    const int saved_host = errno;
    int& guest_errno = *logic_compat_darwin_error();
    const int saved_guest = guest_errno;
    Char* end = nullptr;
    guest_errno = preserved_errno;
    errno = EBUSY;
    const Integer result = parse(input, &end, base);
    const int observed_host = errno;
    const int observed_guest = guest_errno;
    errno = saved_host;
    guest_errno = saved_guest;
    EXPECT_EQ(result, static_cast<Integer>(expected));
    EXPECT_EQ(static_cast<const void*>(end), static_cast<const void*>(input + consumed));
    EXPECT_EQ(observed_host, EBUSY);
    EXPECT_EQ(observed_guest, expected_errno);
}

template <typename Parse> void check_syntax(Parse parse)
{
    check(parse, " \t\n\v\f\r+0179", 0, 15, 10);
    check(parse, "  -0XcaFe!", 0, -51966, 9);
    check(parse, "+0x", 0, 0, 2);
    check(parse, "0xg", 16, 0, 1);
    check(parse, "08", 0, 0, 1);
    check(parse, "-0", 10, 0, 2);
    check(parse, "0b101", 0, 0, 1);
    check(parse, "-0B10", 2, 0, 2);
    check(parse, "0b10", 12, 1596, 4);
    check(parse, "0B10", 16, 2832, 4);
    check(parse, "zZ!", 36, 1295, 2);
    check(parse, "", 0, 0, 0, darwin_einval);
    check(parse, " \t", 10, 0, 0, darwin_einval);
    check(parse, "  +", 10, 0, 0, darwin_einval);
    check(parse, "  - 1", 0, 0, 0, darwin_einval);
    check(parse, "+G", 16, 0, 0, darwin_einval);
    check(parse,
          "\xa0"
          "1",
          10, 0, 0, darwin_einval);
    check(parse, "1\xff", 10, 1, 1);
    for (const int base :
         {-1, 1, 37, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()})
    {
        check(parse, "123", base, 0, 0, darwin_einval);
    }
    EXPECT_EQ(parse(" -012", nullptr, 0), static_cast<decltype(parse("", nullptr, 0))>(-10));
}

TEST(IntegerConversion, SignedSyntaxAndLimits)
{
    const auto verify = [](auto parse)
    {
        using Limits = std::numeric_limits<decltype(parse("", nullptr, 0))>;
        check_syntax(parse);
        check(parse, "9223372036854775807", 10, Limits::max(), 19);
        check(parse, "-9223372036854775808", 10, Limits::min(), 20);
        check(parse, "-0x8000000000000000", 0, Limits::min(), 19);
        check(parse, "922337203685477580800!", 10, Limits::max(), 21, darwin_erange);
        check(parse, "-9223372036854775809!", 10, Limits::min(), 20, darwin_erange);
    };
    verify(parse_long);
    verify(parse_long_long);
}

TEST(IntegerConversion, UnsignedSyntaxAndLimits)
{
    const auto verify = [](auto parse)
    {
        using Limits = std::numeric_limits<decltype(parse("", nullptr, 0))>;
        check_syntax(parse);
        check(parse, "-1", 0, Limits::max(), 2);
        check(parse, "0xffffffffffffffff", 0, Limits::max(), 18);
        check(parse, "18446744073709551615", 10, Limits::max(), 20);
        check(parse, "-18446744073709551615", 10, 1, 21);
        check(parse, "-184467440737095516160?", 10, Limits::max(), 22, darwin_erange);
        check(parse, "+18446744073709551616", 10, Limits::max(), 21, darwin_erange);
    };
    verify(parse_unsigned_long);
    verify(parse_unsigned_long_long);
}

TEST(IntegerConversion, WideConsumesWholeRunesAndPreservesHostErrno)
{
    const wchar_t negative_rune[] = {L'1', -1, L'7', L'\0'};
    const auto verify = [&](auto parse)
    {
        check(parse, negative_rune, 10, 1, 1);
        check(parse, L"\u0131", 10, 0, 0, darwin_einval);
        check(parse, L"-0X", 16, 0, 0, darwin_einval);
        check(parse, L"+0xFf", 0, 255, 5);
        using Limits = std::numeric_limits<decltype(parse(L"", nullptr, 0))>;
        check(parse, L"184467440737095516160!", 10, Limits::max(), 21, darwin_erange);
    };
    verify(parse_wide_long);
    verify(parse_wide_long_long);
    verify(parse_wide_unsigned_long);
    verify(parse_wide_unsigned_long_long);
}

} // namespace
