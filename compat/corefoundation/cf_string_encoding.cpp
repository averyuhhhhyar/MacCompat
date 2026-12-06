// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/corefoundation/cf_string_encoding.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <optional>
#include <string>

namespace logic_compat::runtime
{
namespace
{

struct NamedEncoding
{
    std::string_view name;
    std::uint32_t encoding;
};

struct CodePage
{
    unsigned number;
    std::uint32_t encoding;
};

constexpr std::uint32_t utf7 = 0x04000100;
constexpr std::uint32_t utf8 = 0x08000100;
constexpr std::uint32_t utf16 = 0x0100;
constexpr std::uint32_t utf16_big_endian = 0x10000100;
constexpr std::uint32_t utf32 = 0x0C000100;
constexpr std::uint32_t utf32_big_endian = 0x18000100;
constexpr std::uint32_t iso_8859_base = 0x0200;
constexpr unsigned iso_8859_code_page_base = 28590;
constexpr unsigned iso_8859_parts = 16;

constexpr std::array named_encodings{
    NamedEncoding{"utf-7", utf7},
    NamedEncoding{"utf-8", utf8},
    NamedEncoding{"utf-16", utf16},
    NamedEncoding{"utf-16be", utf16_big_endian},
    NamedEncoding{"utf-16le", 0x14000100},
    NamedEncoding{"utf-32", utf32},
    NamedEncoding{"utf-32be", utf32_big_endian},
    NamedEncoding{"utf-32le", 0x1C000100},
    NamedEncoding{"macintosh", 0x0000},
    NamedEncoding{"us-ascii", 0x0600},
    NamedEncoding{"gb18030", 0x0632},
    NamedEncoding{"iso-2022-jp", 0x0820},
    NamedEncoding{"iso-2022-kr", 0x0840},
    NamedEncoding{"euc-jp", 0x0920},
    NamedEncoding{"gb2312", 0x0930},
    NamedEncoding{"euc-kr", 0x0940},
    NamedEncoding{"shift_jis", 0x0A01},
    NamedEncoding{"koi8-r", 0x0A02},
    NamedEncoding{"big5", 0x0A03},
    NamedEncoding{"koi8-u", 0x0A08},
};

constexpr std::array code_pages{
    CodePage{437, 0x0400},
    CodePage{850, 0x0410},
    CodePage{866, 0x041B},
    CodePage{874, 0x041D},
    CodePage{932, 0x0420},
    CodePage{936, 0x0421},
    CodePage{949, 0x0422},
    CodePage{950, 0x0423},
    CodePage{1200, utf16},
    CodePage{1201, utf16_big_endian},
    CodePage{1250, 0x0501},
    CodePage{1251, 0x0502},
    CodePage{1252, 0x0500},
    CodePage{1253, 0x0503},
    CodePage{1254, 0x0504},
    CodePage{1255, 0x0505},
    CodePage{1256, 0x0506},
    CodePage{1257, 0x0507},
    CodePage{1258, 0x0508},
    CodePage{65000, utf7},
    CodePage{65001, utf8},
    CodePage{65005, utf32},
    CodePage{65006, utf32_big_endian},
};

char ascii_lower(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

auto decimal(std::string_view digits) noexcept -> std::optional<unsigned>
{
    if (digits.empty())
    {
        return std::nullopt;
    }
    unsigned value = 0;
    const auto* const end = digits.data() + digits.size();
    const auto [next, error] = std::from_chars(digits.data(), end, value);
    if (error != std::errc{} || next != end)
    {
        return std::nullopt;
    }
    return value;
}

std::uint32_t from_code_page(std::string_view digits) noexcept
{
    const auto number = decimal(digits);
    if (!number)
    {
        return cf_string_encoding_invalid;
    }
    if (*number > iso_8859_code_page_base && *number <= iso_8859_code_page_base + iso_8859_parts)
    {
        return iso_8859_base + (*number - iso_8859_code_page_base);
    }
    const auto found = std::ranges::find(code_pages, *number, &CodePage::number);
    return found != code_pages.end() ? found->encoding : cf_string_encoding_invalid;
}

} // namespace

std::uint32_t cf_string_encoding_from_iana_name(std::string_view name) noexcept
{
    constexpr std::size_t longest_name = 32;
    if (name.empty() || name.size() > longest_name)
    {
        return cf_string_encoding_invalid;
    }
    std::array<char, longest_name> buffer{};
    std::ranges::transform(name, buffer.begin(), ascii_lower);
    const std::string_view lower(buffer.data(), name.size());

    constexpr std::string_view iso_prefix = "iso-8859-";
    if (lower.starts_with(iso_prefix))
    {
        const auto part = decimal(lower.substr(iso_prefix.size()));
        return part && *part >= 1 && *part <= iso_8859_parts ? iso_8859_base + *part
                                                             : cf_string_encoding_invalid;
    }
    for (const std::string_view prefix : {"windows-", "cp"})
    {
        if (lower.starts_with(prefix))
        {
            return from_code_page(lower.substr(prefix.size()));
        }
    }
    const auto found = std::ranges::find(named_encodings, lower, &NamedEncoding::name);
    return found != named_encodings.end() ? found->encoding : cf_string_encoding_invalid;
}

unsigned long ns_string_encoding_from_cf(std::uint32_t encoding) noexcept
{
    // Variants above the low twelve bits share the base encoding's mapping,
    // except Unicode, where only UTF-16 and UTF-8 have small values.
    switch (encoding & 0xFFFU)
    {
    case 0x100:
        if (encoding == utf16)
        {
            return 10;
        }
        if (encoding == utf8)
        {
            return 4;
        }
        break;
    case 0x000:
        return 30;
    case 0x021:
        return 6;
    case 0x201:
        return 5;
    case 0x202:
        return 9;
    case 0x420:
        return 8;
    case 0x500:
        return 12;
    case 0x501:
        return 15;
    case 0x502:
        return 11;
    case 0x503:
        return 13;
    case 0x504:
        return 14;
    case 0x600:
        return 1;
    case 0x820:
        return 21;
    case 0x920:
        return 3;
    case 0xB01:
        return 2;
    case 0xBFF:
        return 7;
    default:
        break;
    }
    return 0x80000000UL | encoding;
}

} // namespace logic_compat::runtime
