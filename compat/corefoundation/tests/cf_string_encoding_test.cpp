// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/corefoundation/cf_string_encoding.hpp>

#include <gtest/gtest.h>

#include <string>

namespace
{
using logic_compat::runtime::cf_string_encoding_from_iana_name;
using logic_compat::runtime::cf_string_encoding_invalid;
using logic_compat::runtime::ns_string_encoding_from_cf;

TEST(CFStringEncoding, MapsUnicodeNamesIgnoringCase)
{
    EXPECT_EQ(cf_string_encoding_from_iana_name("utf-8"), 0x08000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("UTF-8"), 0x08000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("utf-7"), 0x04000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("Utf-16"), 0x0100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("utf-16be"), 0x10000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("utf-16le"), 0x14000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("utf-32"), 0x0C000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("utf-32be"), 0x18000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("utf-32le"), 0x1C000100U);
}

TEST(CFStringEncoding, MapsIsoPartsAndCodePages)
{
    EXPECT_EQ(cf_string_encoding_from_iana_name("iso-8859-1"), 0x0201U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("ISO-8859-15"), 0x020FU);
    EXPECT_EQ(cf_string_encoding_from_iana_name("iso-8859-16"), 0x0210U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("windows-1252"), 0x0500U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("Windows-1250"), 0x0501U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("cp1251"), 0x0502U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("cp932"), 0x0420U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("cp65001"), 0x08000100U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("windows-28605"), 0x020FU);
}

TEST(CFStringEncoding, MapsNamedWebCharsets)
{
    EXPECT_EQ(cf_string_encoding_from_iana_name("macintosh"), 0U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("US-ASCII"), 0x0600U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("Shift_JIS"), 0x0A01U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("euc-jp"), 0x0920U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("iso-2022-jp"), 0x0820U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("gb2312"), 0x0930U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("gb18030"), 0x0632U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("big5"), 0x0A03U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("euc-kr"), 0x0940U);
    EXPECT_EQ(cf_string_encoding_from_iana_name("koi8-r"), 0x0A02U);
}

TEST(CFStringEncoding, RejectsUnknownAndMalformedNames)
{
    for (const std::string_view name :
         {"", "latin1", "utf8", "iso-8859-", "iso-8859-0", "iso-8859-17", "iso-8859-1x",
          "iso-8859-+1", "iso-8859-99999999999999999999", "windows-", "windows-1259", "cp", "cp0",
          "cp-1252", "cp 1252", "utf-8 ", " utf-8", "macintosh-roman"})
    {
        EXPECT_EQ(cf_string_encoding_from_iana_name(name), cf_string_encoding_invalid) << name;
    }
    EXPECT_EQ(cf_string_encoding_from_iana_name(std::string(33, 'a')), cf_string_encoding_invalid);
    EXPECT_EQ(cf_string_encoding_from_iana_name(std::string_view("utf-8\0", 6)),
              cf_string_encoding_invalid);
    EXPECT_EQ(cf_string_encoding_from_iana_name("\xC3\x9CTF-8"), cf_string_encoding_invalid);
}

TEST(CFStringEncoding, ConvertsToNSStringEncoding)
{
    EXPECT_EQ(ns_string_encoding_from_cf(0x0600), 1UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0B01), 2UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0920), 3UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x08000100), 4UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0201), 5UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0021), 6UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0BFF), 7UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0420), 8UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0202), 9UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0100), 10UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0502), 11UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0500), 12UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0503), 13UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0504), 14UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0501), 15UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0820), 21UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0000), 30UL);
}

TEST(CFStringEncoding, SetsHighBitForOtherEncodings)
{
    EXPECT_EQ(ns_string_encoding_from_cf(0x020F), 0x8000020FUL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x10000100), 0x90000100UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x14000100), 0x94000100UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0C000100), 0x8C000100UL);
    EXPECT_EQ(ns_string_encoding_from_cf(0x0A01), 0x80000A01UL);
    EXPECT_EQ(ns_string_encoding_from_cf(cf_string_encoding_invalid), 0xFFFFFFFFUL);
}
} // namespace
