// SPDX-License-Identifier: GPL-3.0-or-later
// Expected strings follow Apple Libc-1439.141.1 (stdio/FreeBSD/vfprintf.c, gdtoa/FreeBSD/_hdtoa.c)
// as read from source; none was compared with a Mac.
#include <logic_compat/darwin/io.hpp>

#include <array>
#include <cfenv>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>

#include <gtest/gtest.h>
#include <sys/types.h>
#include <xmmintrin.h>

namespace
{

namespace darwin = logic_compat::darwin;

constexpr int darwin_enomem = 12;
constexpr int darwin_efault = 14;
constexpr int darwin_einval = 22;
constexpr int darwin_eoverflow = 84;
constexpr int preserved_errno = 123;

// Intel Darwin's intmax_t, ssize_t, size_t and ptrdiff_t are these types (clang's
// x86_64-apple-macos type macros, xnu bsd/i386/_types.h), so the host arguments below
// have exactly the types a Darwin caller passes. Its int64_t is long long, unlike the host's.
// An unsigned conversion with t takes the unsigned counterpart of ptrdiff_t.
using UnsignedPtrdiff = std::make_unsigned_t<std::ptrdiff_t>;
static_assert(std::is_same_v<std::intmax_t, long> && std::is_same_v<std::uintmax_t, unsigned long>);
static_assert(std::is_same_v<std::size_t, unsigned long> && std::is_same_v<ssize_t, long> &&
              std::is_same_v<std::ptrdiff_t, long>);

template <typename... Arguments>
auto format(const char* pattern, Arguments... arguments) -> std::string
{
    std::string buffer(256, '#');
    *logic_compat_darwin_error() = preserved_errno;
    const auto length = darwin::print_string(buffer.data(), buffer.size(), pattern, arguments...);
    if (length < 0 || static_cast<std::size_t>(length) >= buffer.size())
    {
        return "<length " + std::to_string(length) + ">";
    }
    EXPECT_EQ(buffer[static_cast<std::size_t>(length)], '\0') << pattern;
    EXPECT_EQ(buffer[static_cast<std::size_t>(length) + 1], '#') << pattern;
    EXPECT_EQ(*logic_compat_darwin_error(), preserved_errno) << pattern;
    buffer.resize(static_cast<std::size_t>(length));
    return buffer;
}

auto extended(std::uint64_t significand, unsigned sign_and_exponent) -> long double
{
    long double value = 0;
    const auto narrow = static_cast<std::uint16_t>(sign_and_exponent);
    std::memcpy(&value, &significand, sizeof(significand));
    std::memcpy(reinterpret_cast<char*>(&value) + 8, &narrow, sizeof(narrow));
    return value;
}

auto upper(std::string text) -> std::string
{
    for (auto& character : text)
    {
        character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
    }
    return text;
}

TEST(DarwinFormat, SignedIntegersFollowFlagsWidthPrecisionAndLength)
{
    EXPECT_EQ(format("%d", 0), "0");
    EXPECT_EQ(format("%i", -1), "-1");
    EXPECT_EQ(format("%d", INT_MIN), "-2147483648");
    EXPECT_EQ(format("%5d|%-5d|%05d", 42, 42, 42), "   42|42   |00042");
    EXPECT_EQ(format("%+d|% d|%+ d|% +d|%+05d|% 05d", 7, 7, 7, 7, 7, 7), "+7| 7|+7|+7|+0007| 0007");
    EXPECT_EQ(format("%+d|% d|%05d", -7, -7, -7), "-7|-7|-0007");
    EXPECT_EQ(format("%.3d|%8.3d|%-8.3d|%08.3d", 7, -7, 7, 7), "007|    -007|007     |     007");
    EXPECT_EQ(format("[%.0d][%5.0d][%.d][%+.0d]", 0, 0, 0, 0), "[][     ][][+]");
    EXPECT_EQ(format("%hhd %hd", 0x1ff, 0x18000), "-1 -32768");
    EXPECT_EQ(format("%ld %lld", LONG_MIN, LLONG_MAX), "-9223372036854775808 9223372036854775807");
    EXPECT_EQ(format("%jd %zd %td %li", INTMAX_MIN, ssize_t{-3}, std::ptrdiff_t{-4}, 5L),
              "-9223372036854775808 -3 -4 5");
}

TEST(DarwinFormat, UnsignedIntegersIgnoreSignFlagsAndPrefixNonzeroValues)
{
    EXPECT_EQ(format("%u %+u % u", UINT_MAX, 1U, 2U), "4294967295 1 2");
    EXPECT_EQ(format("%hhu %hu", 0x1ff, 0x1ffff), "255 65535");
    EXPECT_EQ(format("%lu %llu %ju %zu %tu", ULONG_MAX, ULLONG_MAX, UINTMAX_MAX, std::size_t{7},
                     UnsignedPtrdiff{ULONG_MAX}),
              "18446744073709551615 18446744073709551615 18446744073709551615 7 "
              "18446744073709551615");
    EXPECT_EQ(format("%o|%#o|%#o|%#.0o|%.0o|%#.3o|%#5o", 8U, 8U, 0U, 0U, 0U, 1U, 8U),
              "10|010|0|0||001|  010");
    EXPECT_EQ(format("%x|%X|%#x|%#X|%#x", 255U, 255U, 255U, 255U, 0U), "ff|FF|0xff|0XFF|0");
    EXPECT_EQ(format("%#010x|%#-10x|%#.4x|%#10.4x", 255U, 255U, 255U, 255U),
              "0x000000ff|0xff      |0x00ff|    0x00ff");
    EXPECT_EQ(format("$SwiftEmergencyPlaceholderClassName%016lx", 0x7ff812345678UL),
              "$SwiftEmergencyPlaceholderClassName00007ff812345678");
    EXPECT_EQ(format("%0.16lx %0.16tx %llX %#zx %#llx", 0xabcUL, UnsignedPtrdiff{0x12}, 0xbeefULL,
                     std::size_t{16}, 0ULL),
              "0000000000000abc 0000000000000012 BEEF 0x10 0");
}

TEST(DarwinFormat, EachLengthModifierReadsItsOwnType)
{
    // Twenty integers: all but three are read from the overflow area.
    EXPECT_EQ(format("%ld %lld %jd %zd %td|%lu %llu %ju %zu %tu|%lx %llX %jo %zx %tx|"
                     "%li %lli %ji %zi %ti",
                     long{-1}, static_cast<long long>(-2), std::intmax_t{-3}, ssize_t{-4},
                     std::ptrdiff_t{-5}, 1UL, 2ULL, std::uintmax_t{3}, std::size_t{4},
                     UnsignedPtrdiff{5}, 0xaUL, 0xbULL, std::uintmax_t{8}, std::size_t{0xd},
                     UnsignedPtrdiff{0xe}, long{6}, static_cast<long long>(-7), std::intmax_t{8},
                     ssize_t{-9}, std::ptrdiff_t{10}),
              "-1 -2 -3 -4 -5|1 2 3 4 5|a B 10 d e|6 -7 8 -9 10");
    EXPECT_EQ(format("%ld %lld %jd %zd %td", LONG_MIN, LLONG_MIN, INTMAX_MIN,
                     std::numeric_limits<ssize_t>::min(), PTRDIFF_MIN),
              "-9223372036854775808 -9223372036854775808 -9223372036854775808 "
              "-9223372036854775808 -9223372036854775808");
    EXPECT_EQ(format("%lx %llx %jx %zx %tx", ULONG_MAX, ULLONG_MAX, UINTMAX_MAX, SIZE_MAX,
                     UnsignedPtrdiff{ULONG_MAX}),
              "ffffffffffffffff ffffffffffffffff ffffffffffffffff ffffffffffffffff "
              "ffffffffffffffff");
}

TEST(DarwinFormat, PointersAlwaysCarryThePrefix)
{
    EXPECT_EQ(format("%p", static_cast<void*>(nullptr)), "0x0");
    EXPECT_EQ(format("%p", reinterpret_cast<void*>(std::uintptr_t{0x7ffeefbff5c8})),
              "0x7ffeefbff5c8");
    EXPECT_EQ(format("%14p|%-14p|%014p|%+p", reinterpret_cast<void*>(std::uintptr_t{0x1234}),
                     reinterpret_cast<void*>(std::uintptr_t{0x1234}),
                     reinterpret_cast<void*>(std::uintptr_t{0x1234}),
                     reinterpret_cast<void*>(std::uintptr_t{0x1234})),
              "        0x1234|0x1234        |0x000000001234|0x1234");
    EXPECT_EQ(
        format("<%s %p depth = %u>", "Type", reinterpret_cast<void*>(std::uintptr_t{0x10}), 3U),
        "<Type 0x10 depth = 3>");
}

TEST(DarwinFormat, WidthAndPrecisionArguments)
{
    EXPECT_EQ(format("%*d|%*d|%.*d|%.*d|%*.*d", 5, 42, -5, 42, 3, 7, -1, 0, 6, 3, 7),
              "   42|42   |007|0|   007");
    EXPECT_EQ(format("[%*.*s] [%.*s] [%*s]", 4, 2, "width", -1, "all", -6, "left"),
              "[  wi] [all] [left  ]");
}

TEST(DarwinFormat, CharactersAndStringsZeroPadAndKeepNullText)
{
    EXPECT_EQ(format("%c%c|%3c|%-3c|%03c", 'o', 'k', 'a', 'b', 'c'), "ok|  a|b  |00c");
    EXPECT_EQ(format("%s|%.3s|%8.3s|%-8s|%05s|%.0s|", "plain", "truncate", "truncate", "left", "ab",
                     "gone"),
              "plain|tru|     tru|left    |000ab||");
    const char* missing = nullptr;
    EXPECT_EQ(format("%s|%.3s|%8s", missing, missing, missing), "(null)|(nu|  (null)");
    char writable[] = "writable";
    char* mutable_text = writable;
    const char* constant_text = "constant";
    const std::string owned = "owned";
    unsigned char bytes[] = {'b', 'y', 't', 'e', 's', '\0'};
    EXPECT_EQ(
        format("%s %s %s %.4s %s", mutable_text, constant_text, owned.c_str(), writable, bytes),
        "writable constant owned writ bytes");
    EXPECT_EQ(format("100%% %s%%", "done"), "100% done%");
    EXPECT_EQ(format("%s:%d: %s", "file.cpp", 12, "message"), "file.cpp:12: message");
    EXPECT_EQ(format(""), "");

    std::array<char, 8> buffer;
    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), buffer.size(), "a%cb", 0), 3);
    EXPECT_EQ(std::string_view(buffer.data(), 5), std::string_view("a\0b\0#", 5));
}

struct DoubleCase
{
    double value;
    const char* lower;
};

TEST(DarwinFormat, HexadecimalDoublesAreNormalizedIncludingSubnormals)
{
    const DoubleCase cases[] = {
        {1.0, "0x1p+0"},
        {-2.5, "-0x1.4p+1"},
        {0.1, "0x1.999999999999ap-4"},
        {0x1.abcdefp+10, "0x1.abcdefp+10"},
        {0.0, "0x0p+0"},
        {-0.0, "-0x0p+0"},
        {DBL_MAX, "0x1.fffffffffffffp+1023"},
        {-DBL_MAX, "-0x1.fffffffffffffp+1023"},
        {DBL_MIN, "0x1p-1022"},
        {DBL_TRUE_MIN, "0x1p-1074"},
        {-DBL_TRUE_MIN, "-0x1p-1074"},
        {0x0.fffffffffffffp-1022, "0x1.ffffffffffffep-1023"},
        {-0x0.8p-1022, "-0x1p-1023"},
        {0x0.0000000000003p-1022, "0x1.8p-1073"},
        {0x0.0123456789abcp-1022, "0x1.23456789abcp-1030"},
        {std::numeric_limits<double>::infinity(), "inf"},
        {-std::numeric_limits<double>::infinity(), "-inf"},
        {std::numeric_limits<double>::quiet_NaN(), "nan"},
        {-std::numeric_limits<double>::quiet_NaN(), "nan"},
        {std::numeric_limits<double>::signaling_NaN(), "nan"},
    };
    for (const auto& [value, lower] : cases)
    {
        EXPECT_EQ(format("%a", value), lower);
        EXPECT_EQ(format("%A", value), upper(lower));
        // libc++abi's FloatLiteralImpl<double>: "%a" into char[32].
        std::array<char, 32> buffer;
        const auto length = darwin::print_string(buffer.data(), buffer.size(), "%a", value);
        ASSERT_EQ(length, static_cast<int>(std::strlen(lower)));
        EXPECT_STREQ(buffer.data(), lower);
    }
}

struct FloatCase
{
    float value;
    const char* lower;
};

TEST(DarwinFormat, HexadecimalFloatsPromoteToDouble)
{
    const FloatCase cases[] = {
        {1.0F, "0x1p+0"},
        {3.14F, "0x1.91eb86p+1"},
        {-0.1F, "-0x1.99999ap-4"},
        {0.0F, "0x0p+0"},
        {-0.0F, "-0x0p+0"},
        {FLT_MAX, "0x1.fffffep+127"},
        {-FLT_MAX, "-0x1.fffffep+127"},
        {FLT_MIN, "0x1p-126"},
        {FLT_TRUE_MIN, "0x1p-149"},
        {-FLT_TRUE_MIN, "-0x1p-149"},
        {0x0.fffffep-126F, "0x1.fffffcp-127"},
        {0x0.000006p-126F, "0x1.8p-148"},
        {std::numeric_limits<float>::infinity(), "inf"},
        {-std::numeric_limits<float>::infinity(), "-inf"},
        {std::numeric_limits<float>::quiet_NaN(), "nan"},
        {-std::numeric_limits<float>::quiet_NaN(), "nan"},
    };
    for (const auto& [value, lower] : cases)
    {
        // libc++abi's FloatLiteralImpl<float>: "%af" into char[24].
        std::array<char, 24> buffer;
        const auto length = darwin::print_string(buffer.data(), buffer.size(), "%af", value);
        const auto expected = std::string(lower) + "f";
        ASSERT_EQ(length, static_cast<int>(expected.size()));
        EXPECT_EQ(buffer.data(), expected);
    }
}

struct ExtendedCase
{
    long double value;
    const char* lower;
};

TEST(DarwinFormat, HexadecimalLongDoublesLeadWithTheTopNibble)
{
    const auto infinity = std::numeric_limits<long double>::infinity();
    const auto quiet = std::numeric_limits<long double>::quiet_NaN();
    const ExtendedCase cases[] = {
        {1.0L, "0x8p-3"},
        {-2.5L, "-0xap-2"},
        {3.0L, "0xcp-2"},
        {0.1L, "0xc.ccccccccccccccdp-7"},
        {0.0L, "0x0p+0"},
        {-0.0L, "-0x0p+0"},
        {LDBL_MAX, "0xf.fffffffffffffffp+16380"},
        {-LDBL_MAX, "-0xf.fffffffffffffffp+16380"},
        {LDBL_MIN, "0x8p-16385"},
        {extended(1, 0), "0x8p-16448"},
        {extended(1, 0x8000), "-0x8p-16448"},
        {extended(0x7fffffffffffffffULL, 0), "0xf.ffffffffffffffep-16386"},
        {extended(0x4000000000000000ULL, 0x8000), "-0x8p-16386"},
        {extended(0xabcdefULL, 0), "0xa.bcdefp-16425"},
        {extended(0xfedcba9876543210ULL, 0x8000 | 0x1234), "-0xf.edcba987654321p-11726"},
        {infinity, "inf"},
        {-infinity, "-inf"},
        {quiet, "nan"},
        {-quiet, "nan"},
        {extended(0xa000000000000001ULL, 0x7fff), "nan"},
    };
    for (const auto& [value, lower] : cases)
    {
        EXPECT_EQ(format("%La", value), lower);
        EXPECT_EQ(format("%LA", value), upper(lower));
        // libc++abi's FloatLiteralImpl<long double>: "%LaL" into char[42].
        std::array<char, 42> buffer;
        const auto length = darwin::print_string(buffer.data(), buffer.size(), "%LaL", value);
        const auto expected = std::string(lower) + "L";
        ASSERT_EQ(length, static_cast<int>(expected.size()));
        EXPECT_EQ(buffer.data(), expected);
    }
}

// Libc's result for these x87 encodings depends on a closed-source classifier, so the
// expectations below are this project's defined behavior.
TEST(DarwinFormat, NoncanonicalLongDoublesHaveADefinedResult)
{
    const auto unnormal = extended(0x4000000000000000ULL, 0x4000);
    const auto pseudo_infinity = extended(0, 0x7fff);
    const auto pseudo_nan = extended(0x4000000000000000ULL, 0xffff);
    const auto pseudo_denormal = extended(0x8000000000000000ULL, 0x8000);
    EXPECT_EQ(format("%La|%La|%La|%La", unnormal, pseudo_infinity, pseudo_nan, pseudo_denormal),
              "nan|nan|nan|-0x8p-16385");
    EXPECT_EQ(format("%Lf|%LE|%Le", unnormal, pseudo_infinity, pseudo_denormal),
              "nan|NAN|-3.362103e-4932");
}

TEST(DarwinFormat, HexadecimalFloatsFollowFlagsAndWidth)
{
    const auto infinity = std::numeric_limits<double>::infinity();
    const auto quiet = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(format("%+a|% a|%#a|%#a|%#a", 1.0, 1.0, 1.0, 1.5, 0.0),
              "+0x1p+0| 0x1p+0|0x1.p+0|0x1.8p+0|0x0.p+0");
    EXPECT_EQ(format("%12a|%-12a|%012a|%+012a|%-012a|", 1.0, 1.0, 1.0, -1.0, 1.0),
              "      0x1p+0|0x1p+0      |0x0000001p+0|-0x000001p+0|0x1p+0      |");
    EXPECT_EQ(format("%+a|% a|%08a|%-8a|%+A", quiet, -quiet, quiet, quiet, quiet),
              "nan|nan|     nan|nan     |NAN");
    EXPECT_EQ(format("%+a|% a|%08a|%-8a|%+A", infinity, infinity, -infinity, infinity, infinity),
              "+inf| inf|    -inf|inf     |+INF");
    EXPECT_EQ(format("%*La|%-*La|", 10, 1.0L, 10, 1.0L), "    0x8p-3|0x8p-3    |");
}

TEST(DarwinFormat, DecimalFloatsMatchLibcInRoundToNearest)
{
    EXPECT_EQ(format("%f|%f|%f", 1.5, -0.0, 1e-7), "1.500000|-0.000000|0.000000");
    EXPECT_EQ(format("%.0f|%.0f|%.0f|%.0f|%#.0f", 0.5, 1.5, 2.5, 3.5, 3.0), "0|2|2|4|3.");
    EXPECT_EQ(format("%.2f|%.3f|%.1f", -1.005, 2.0625, 0.25), "-1.00|2.062|0.2");
    EXPECT_EQ(format("%10.3f|%-10.3f|%010.3f|%+.1f|% .1f", 3.14159, 3.14159, -1.5, 2.0, 2.0),
              "     3.142|3.142     |-00001.500|+2.0| 2.0");
    EXPECT_EQ(format("%e|%E|%.0e|%#.0e|%.3e", 12345.678, 12345.678, 12345.678, 12345.678, 0.0),
              "1.234568e+04|1.234568E+04|1e+04|1.e+04|0.000e+00");
    EXPECT_EQ(format("%e|%e|%.2e", 1e100, 1e-100, 0x1p-11), "1.000000e+100|1.000000e-100|4.88e-04");
    EXPECT_EQ(format("%F|%f", 1.25F, 16777216.0F), "1.250000|16777216.000000");
    EXPECT_EQ(format("%Lf|%LF|%Le|%.3LE", 1.5L, -2.25L, 1.0L, LDBL_MAX),
              "1.500000|-2.250000|1.000000e+00|1.190E+4932");
    // libc++ money_put formats the amount with "%.0Lf" into char[100].
    EXPECT_EQ(format("%.0Lf", 123456789012345678.0L), "123456789012345678");
    EXPECT_EQ(format("%.0Lf", -0.5L), "-0");
}

TEST(DarwinFormat, DecimalInfinitiesKeepTheirSignAndNanHasNone)
{
    const auto infinity = std::numeric_limits<double>::infinity();
    const auto quiet = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(format("%f|%F|%e|%E", infinity, -infinity, -infinity, infinity), "inf|-INF|-inf|INF");
    EXPECT_EQ(format("%f|%F|%e|%E|%+f|% f", quiet, -quiet, -quiet, quiet, quiet, -quiet),
              "nan|NAN|nan|NAN|nan|nan");
    EXPECT_EQ(format("%+f|% f|%08f|%0+8f|%-8f|", infinity, infinity, -infinity, infinity, infinity),
              "+inf| inf|    -inf|    +inf|inf     |");
    EXPECT_EQ(format("%08f|%-8f|%.2f|", quiet, quiet, quiet), "     nan|nan     |nan|");
    const auto wide = std::numeric_limits<long double>::infinity();
    EXPECT_EQ(format("%Lf|%Lf|%LE", -wide, -std::numeric_limits<long double>::quiet_NaN(), wide),
              "-inf|nan|INF");
}

TEST(DarwinFormat, LargeMagnitudesAndPrecisionsAreExactAndZeroExtended)
{
    std::string buffer(40000, '#');
    auto length = darwin::print_string(buffer.data(), buffer.size(), "%f", DBL_MAX);
    ASSERT_EQ(length, 316);
    EXPECT_EQ(std::string_view(buffer.data(), 20), "17976931348623157081");
    EXPECT_EQ(std::string_view(buffer.data() + 299, 17), "4124858368.000000");

    length = darwin::print_string(buffer.data(), buffer.size(), "%Lf", -LDBL_MAX);
    ASSERT_EQ(length, 4941);
    EXPECT_EQ(std::string_view(buffer.data(), 20), "-1189731495357231765");
    EXPECT_EQ(std::string_view(buffer.data() + 4924, 17), "1989770240.000000");

    length = darwin::print_string(buffer.data(), buffer.size(), "%.20000f", 0.5);
    ASSERT_EQ(length, 20002);
    EXPECT_EQ(std::string_view(buffer.data(), 4), "0.50");
    EXPECT_EQ(std::string_view(buffer.data(), 20002).find_first_not_of('0', 3), std::string::npos);

    length = darwin::print_string(buffer.data(), buffer.size(), "%.17000Le", extended(1, 0));
    ASSERT_EQ(length, 17008);
    EXPECT_EQ(std::string_view(buffer.data(), 12), "3.6451995318");
    EXPECT_EQ(std::string_view(buffer.data() + 11490, 8), "70312500");
    EXPECT_EQ(std::string_view(buffer.data() + 16990, 18), "000000000000e-4951");

    length = darwin::print_string(buffer.data(), buffer.size(), "%.1074f", DBL_TRUE_MIN);
    ASSERT_EQ(length, 1076);
    EXPECT_EQ(std::string_view(buffer.data() + 1070, 6), "265625");
}

class RoundingMode
{
  public:
    explicit RoundingMode(int mode) : saved_(std::fegetround())
    {
        std::fesetround(mode);
    }
    RoundingMode(const RoundingMode&) = delete;
    RoundingMode& operator=(const RoundingMode&) = delete;
    ~RoundingMode()
    {
        std::fesetround(saved_);
    }

  private:
    int saved_;
};

TEST(DarwinFormat, DecimalFloatsAreRejectedOutsideRoundToNearest)
{
    for (const int mode : {FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO})
    {
        const RoundingMode directed(mode);
        std::array<char, 16> buffer;
        buffer.fill('#');
        *logic_compat_darwin_error() = preserved_errno;
        EXPECT_EQ(darwin::print_string(buffer.data(), buffer.size(), "%d %f", 1, 0.04), -1);
        EXPECT_EQ(*logic_compat_darwin_error(), darwin_einval);
        EXPECT_EQ(std::string_view(buffer.data(), 3), std::string_view("\0##", 3));
        EXPECT_EQ(format("%a|%La|%d", 0.1, 0.1L, 3),
                  "0x1.999999999999ap-4|0xc.ccccccccccccccdp-7|3");
    }
}

class ControlStatus
{
  public:
    explicit ControlStatus(unsigned value) : saved_(_mm_getcsr())
    {
        _mm_setcsr(value);
    }
    ControlStatus(const ControlStatus&) = delete;
    ControlStatus& operator=(const ControlStatus&) = delete;
    ~ControlStatus()
    {
        _mm_setcsr(saved_);
    }

  private:
    unsigned saved_;
};

TEST(DarwinFormat, DecimalFloatsAreRejectedWhenOnlySseRoundsDirected)
{
    const ControlStatus directed((_mm_getcsr() & ~_MM_ROUND_MASK) | _MM_ROUND_TOWARD_ZERO);
    std::array<char, 16> buffer;
    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), buffer.size(), "%.1e", 0.04), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_einval);
    EXPECT_EQ(buffer[0], '\0');
    EXPECT_EQ(format("%a", 0.1), "0x1.999999999999ap-4");
}

// Audio threads commonly run with denormals-are-zero set.
TEST(DarwinFormat, SubnormalDoublesPrintAsZeroWhileDenormalsAreZero)
{
    constexpr unsigned denormals_are_zero = 0x0040;
    const ControlStatus flushed(_mm_getcsr() | denormals_are_zero);
    EXPECT_EQ(
        format("%a|%A|%e|%.3f", DBL_TRUE_MIN, -0x0.8p-1022, 0x0.fffffffffffffp-1022, -DBL_TRUE_MIN),
        "0x0p+0|-0X0P+0|0.000000e+00|-0.000");
    EXPECT_EQ(format("%a|%e|%La|%Le", DBL_MIN, DBL_MIN, extended(1, 0), extended(1, 0)),
              "0x1p-1022|2.225074e-308|0x8p-16448|3.645200e-4951");
}

TEST(DarwinFormat, TruncatesAndReportsTheFullLength)
{
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%s=%d", "value", 12345), 11);

    std::array<char, 16> buffer;
    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), 0, "%s=%d", "value", 12345), 11);
    EXPECT_EQ(buffer[0], '#');
    EXPECT_EQ(darwin::print_string(buffer.data(), 1, "%s=%d", "value", 12345), 11);
    EXPECT_EQ(std::string_view(buffer.data(), 2), std::string_view("\0#", 2));

    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), 8, "%s=%d", "value", 12345), 11);
    EXPECT_EQ(std::string_view(buffer.data(), 9), std::string_view("value=1\0#", 9));
    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), 11, "%s=%d", "value", 12345), 11);
    EXPECT_EQ(std::string_view(buffer.data(), 12), std::string_view("value=1234\0#", 12));
    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), 12, "%s=%d", "value", 12345), 11);
    EXPECT_EQ(std::string_view(buffer.data(), 13), std::string_view("value=12345\0#", 13));

    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), 6, "%08.3f|%-6d|", 3.14159, 7), 16);
    EXPECT_EQ(std::string_view(buffer.data(), 7), std::string_view("0003.\0#", 7));

    // Intel Libc clamps an oversized size instead of failing.
    buffer.fill('#');
    EXPECT_EQ(
        darwin::print_string(buffer.data(), std::numeric_limits<std::size_t>::max(), "%d", 42), 2);
    EXPECT_EQ(std::string_view(buffer.data(), 4), std::string_view("42\0#", 4));
    EXPECT_EQ(darwin::print_string(buffer.data(), std::size_t{INT_MAX} + 2, "%s", "big"), 3);
    EXPECT_EQ(*logic_compat_darwin_error(), preserved_errno);
}

TEST(DarwinFormat, FailsWithOverflowOnceTheLengthReachesIntMax)
{
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%*s", INT_MAX - 1, ""), INT_MAX - 1);
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%-*d", INT_MAX - 1, 5), INT_MAX - 1);
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%.*d", INT_MAX - 1, 5), INT_MAX - 1);
    EXPECT_EQ(*logic_compat_darwin_error(), preserved_errno);

    EXPECT_EQ(darwin::print_string(nullptr, 0, "%*s", INT_MAX, ""), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_eoverflow);
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%*s", INT_MIN, ""), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_eoverflow);
    for (const char* pattern :
         {"%2147483647d", "%.2147483647d", "%99999999999999999999d", "%2147483647c"})
    {
        *logic_compat_darwin_error() = preserved_errno;
        EXPECT_EQ(darwin::print_string(nullptr, 0, pattern, 0), -1) << pattern;
        EXPECT_EQ(*logic_compat_darwin_error(), darwin_eoverflow) << pattern;
    }
    for (const char* pattern :
         {"%2147483647a", "%2147483647f", "%.2147483647f", "%.2147483647e", "%#.2147483646f"})
    {
        *logic_compat_darwin_error() = preserved_errno;
        EXPECT_EQ(darwin::print_string(nullptr, 0, pattern, 0.0), -1) << pattern;
        EXPECT_EQ(*logic_compat_darwin_error(), darwin_eoverflow) << pattern;
    }
    for (const char* pattern : {"%2147483647La", "%.2147483647Lf", "%.2147483647LE"})
    {
        *logic_compat_darwin_error() = preserved_errno;
        EXPECT_EQ(darwin::print_string(nullptr, 0, pattern, 0.0L), -1) << pattern;
        EXPECT_EQ(*logic_compat_darwin_error(), darwin_eoverflow) << pattern;
    }

    // Libc drops the precision of an infinity or NaN, so only their width can overflow.
    const auto quiet = std::numeric_limits<double>::quiet_NaN();
    const auto infinity = std::numeric_limits<long double>::infinity();
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%.2147483647f", quiet), 3);
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%.2147483647LE", -infinity), 4);
    EXPECT_EQ(*logic_compat_darwin_error(), preserved_errno);
    EXPECT_EQ(darwin::print_string(nullptr, 0, "%2147483647f", quiet), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_eoverflow);

    // Everything before the failing piece stays in the buffer.
    std::array<char, 16> buffer;
    buffer.fill('#');
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_string(buffer.data(), buffer.size(), "ab%dc%*dz", 7, INT_MAX - 4, 1),
              -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_eoverflow);
    EXPECT_EQ(std::string_view(buffer.data(), 6), std::string_view("ab7c\0#", 6));
    buffer.fill('#');
    EXPECT_EQ(darwin::print_string(buffer.data(), buffer.size(), "%*sx", INT_MAX - 1, ""), -1);
    EXPECT_EQ(buffer[15], '\0');
    EXPECT_EQ(std::string_view(buffer.data(), 15), std::string(15, ' '));
}

TEST(DarwinFormat, RejectsUnvettedFormatsBeforeTouchingArgumentsOrOutput)
{
    int untouched = 37;
    for (const char* pattern :
         {"%n",  "%m",   "%g",  "%G",  "%Lg", "%.3a", "%.La",  "%.*a",  "%.0LA",   "%ls",
          "%lc", "%S",   "%C",  "%D",  "%O",  "%U",   "%Ld",   "%Lx",   "%lf",     "%la",
          "%hf", "%hhs", "%lp", "%hc", "%'d", "%1$d", "%*1$d", "%vd",   "%qd",     "%y",
          "%",   "%5",   "%.",  "%l",  "%-",  "% %",  "%5%",   "%I64d", "%lld %n", "ok %d then %k",
          "%d%"})
    {
        std::array<char, 16> buffer;
        buffer.fill('#');
        *logic_compat_darwin_error() = preserved_errno;
        EXPECT_EQ(darwin::print_string(buffer.data(), buffer.size(), pattern, &untouched), -1)
            << pattern;
        EXPECT_EQ(*logic_compat_darwin_error(), darwin_einval) << pattern;
        EXPECT_EQ(std::string_view(buffer.data(), 3), std::string_view("\0##", 3)) << pattern;

        *logic_compat_darwin_error() = preserved_errno;
        EXPECT_EQ(darwin::print_string(nullptr, 0, pattern, &untouched), -1) << pattern;
        EXPECT_EQ(*logic_compat_darwin_error(), darwin_einval) << pattern;

        char* allocated = buffer.data();
        *logic_compat_darwin_error() = preserved_errno;
        EXPECT_EQ(darwin::print_allocated_string(&allocated, pattern, &untouched), -1) << pattern;
        EXPECT_EQ(*logic_compat_darwin_error(), darwin_einval) << pattern;
        EXPECT_EQ(allocated, nullptr) << pattern;
    }
    EXPECT_EQ(untouched, 37);
}

TEST(DarwinFormat, ReportsNullPointersAsFaults)
{
    std::array<char, 4> buffer{'#', '#', '#', '#'};
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_string(buffer.data(), buffer.size(), nullptr), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_efault);
    EXPECT_EQ(buffer[0], '#');
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_string(nullptr, 4, "text"), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_efault);

    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_allocated_string(nullptr, "text"), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_efault);
    char* allocated = buffer.data();
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_allocated_string(&allocated, nullptr), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_efault);
    EXPECT_EQ(allocated, nullptr);
}

TEST(DarwinFormat, AllocatesAResultTheCallerFrees)
{
    char* text = nullptr;
    *logic_compat_darwin_error() = preserved_errno;
    ASSERT_EQ(darwin::print_allocated_string(&text, "%s %d %a", "value", 7, 0x1p-1074), 17);
    EXPECT_STREQ(text, "value 7 0x1p-1074");
    std::free(text);

    ASSERT_EQ(darwin::print_allocated_string(&text, ""), 0);
    ASSERT_NE(text, nullptr);
    EXPECT_STREQ(text, "");
    std::free(text);

    ASSERT_EQ(darwin::print_allocated_string(&text, "%s%05000d|%-3000s|", "grow", 7, "x"), 8006);
    ASSERT_NE(text, nullptr);
    EXPECT_EQ(std::strlen(text), 8006U);
    EXPECT_EQ(std::string_view(text, 6), "grow00");
    EXPECT_EQ(std::string_view(text + 5002, 5), "07|x ");
    EXPECT_EQ(std::string_view(text + 8003, 3), "  |");
    std::free(text);
    EXPECT_EQ(*logic_compat_darwin_error(), preserved_errno);
}

// Libc's vasprintf replaces every failure with ENOMEM and a null result.
TEST(DarwinFormat, AllocatingOverflowStoresNullAndReportsNoMemory)
{
    std::array<char, 1> sentinel{};
    char* text = sentinel.data();
    *logic_compat_darwin_error() = preserved_errno;
    EXPECT_EQ(darwin::print_allocated_string(&text, "%*s", INT_MAX, ""), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_enomem);
    EXPECT_EQ(text, nullptr);
}

auto forward(char* buffer, std::size_t size, const char* pattern, ...) -> int
{
    std::va_list arguments;
    va_start(arguments, pattern);
    const auto length = darwin::vprint_string(buffer, size, pattern, arguments);
    va_end(arguments);
    return length;
}

auto allocate(char** result, const char* pattern, ...) -> int
{
    std::va_list arguments;
    va_start(arguments, pattern);
    const auto length = darwin::vprint_allocated_string(result, pattern, arguments);
    va_end(arguments);
    return length;
}

thread_local unsigned* large_allocation_attempts{};

bool reject_large_allocation(std::size_t size)
{
    if (large_allocation_attempts && size > 4096)
    {
        ++*large_allocation_attempts;
        return true;
    }
    return false;
}

TEST(DarwinFormat, AllocatingOverflowDoesNotAllocateTheRepresentablePrefix)
{
    unsigned attempts = 0;
    char sentinel{};
    char* text = &sentinel;
    large_allocation_attempts = &attempts;
    const int length = allocate(&text, "%8192s%*s", "", INT_MAX - 8192, "");
    large_allocation_attempts = nullptr;
    EXPECT_EQ(attempts, 0U);
    EXPECT_EQ(length, -1);
    EXPECT_EQ(text, nullptr);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_enomem);
}

TEST(DarwinFormat, AllocatingFormatFailsCleanlyWhenResultStorageIsUnavailable)
{
    unsigned attempts = 0;
    char sentinel{};
    char* text = &sentinel;
    large_allocation_attempts = &attempts;
    const int length = allocate(&text, "%8192s", "");
    large_allocation_attempts = nullptr;
    EXPECT_GT(attempts, 0U);
    EXPECT_EQ(length, -1);
    EXPECT_EQ(text, nullptr);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_enomem);
}

TEST(DarwinFormat, AllocatingFormatRejectsUnsupportedConversionsAndNullPointers)
{
    char sentinel{};
    char* text = &sentinel;
    int untouched = 37;
    EXPECT_EQ(allocate(&text, "body%n", &untouched), -1);
    EXPECT_EQ(text, nullptr);
    EXPECT_EQ(untouched, 37);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_einval);

    text = &sentinel;
    EXPECT_EQ(allocate(&text, nullptr), -1);
    EXPECT_EQ(text, nullptr);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_efault);
    EXPECT_EQ(allocate(nullptr, "body"), -1);
    EXPECT_EQ(*logic_compat_darwin_error(), darwin_efault);
}

void check_reuse(const char* pattern, ...)
{
    std::va_list arguments;
    va_start(arguments, pattern);
    char* allocated = nullptr;
    const auto length = darwin::vprint_allocated_string(&allocated, pattern, arguments);
    std::array<char, 32> repeated{};
    const auto again = darwin::vprint_string(repeated.data(), repeated.size(), pattern, arguments);
    va_end(arguments);
    EXPECT_EQ(length, 11);
    EXPECT_EQ(again, length);
    EXPECT_STREQ(allocated, "1:2:3:4:5:6");
    EXPECT_STREQ(repeated.data(), "1:2:3:4:5:6");
    std::free(allocated);
}

TEST(DarwinFormat, AllocatingRendererUsesItsOwnCopyOfTheList)
{
    check_reuse("%d:%d:%d:%d:%d:%d", 1, 2, 3, 4, 5, 6);
}

TEST(DarwinFormat, ArgumentListsCrossRegistersAndTheStack)
{
    const char* pattern =
        "%d %ld %u %d %d %d %d %s|%f %f %f %f %f %f %f %f %.1f %a|%La %Lf %c %lld";
    const char* expected = "1 2 3 4 5 6 7 eight|1.000000 2.000000 3.000000 4.000000 5.000000 "
                           "6.000000 7.000000 8.000000 9.5 0x1.4p+3|0x8p-16448 2.500000 z -9";
    std::array<char, 256> buffer;
    ASSERT_EQ(forward(buffer.data(), buffer.size(), pattern, 1, 2L, 3U, 4, 5, 6, 7, "eight", 1.0,
                      2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.5, 10.0, extended(1, 0), 2.5L, 'z',
                      -9LL),
              static_cast<int>(std::strlen(expected)));
    EXPECT_STREQ(buffer.data(), expected);

    char* text = nullptr;
    ASSERT_EQ(allocate(&text, pattern, 1, 2L, 3U, 4, 5, 6, 7, "eight", 1.0, 2.0, 3.0, 4.0,
                                5.0, 6.0, 7.0, 8.0, 9.5, 10.0, extended(1, 0), 2.5L, 'z', -9LL),
              static_cast<int>(std::strlen(expected)));
    EXPECT_STREQ(text, expected);
    std::free(text);

    // swift_asprintf measures with a null buffer, then formats the same list again.
    const auto measured =
        forward(nullptr, 0, "<%s %p depth = %u>", "T", static_cast<void*>(nullptr), 2U);
    ASSERT_EQ(measured, static_cast<int>(std::strlen("<T 0x0 depth = 2>")));
    ASSERT_EQ(forward(buffer.data(), static_cast<std::size_t>(measured) + 1, "<%s %p depth = %u>",
                      "T", static_cast<void*>(nullptr), 2U),
              measured);
    EXPECT_STREQ(buffer.data(), "<T 0x0 depth = 2>");
}

} // namespace

extern "C" void* __real_malloc(std::size_t size);
extern "C" void* __real_realloc(void* ptr, std::size_t size);

extern "C" void* __wrap_malloc(std::size_t size)
{
    return reject_large_allocation(size) ? nullptr : __real_malloc(size);
}

extern "C" void* __wrap_realloc(void* ptr, std::size_t size)
{
    return reject_large_allocation(size) ? nullptr : __real_realloc(ptr, size);
}
