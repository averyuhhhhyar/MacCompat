// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/libutil/expand_number.hpp>

#include <charconv>
#include <limits>
#include <string_view>

namespace logic_compat::libutil
{
namespace
{

constexpr int darwin_einval = 22;
constexpr int darwin_erange = 34;

int fail(int error) noexcept
{
    *logic_compat_darwin_error() = error;
    return -1;
}

} // namespace

int expand_number(const char* input, unsigned long long* output) noexcept
{
    static_assert(std::numeric_limits<unsigned long long>::digits == 64);
    std::string_view text(input);
    const auto first = text.find_first_not_of(" \t\n\r\f\v");
    if (first == text.npos)
    {
        return fail(darwin_einval);
    }
    text.remove_prefix(first);
    const bool negative = text.front() == '-';
    if (negative || text.front() == '+')
    {
        text.remove_prefix(1);
    }

    int base = text.starts_with('0') ? 8 : 10;
    if (text.starts_with("0x") || text.starts_with("0X"))
    {
        base = 16;
        text.remove_prefix(2);
    }
    unsigned long long number = 0;
    const auto* end = text.data() + text.size();
    const auto [suffix, error] = std::from_chars(text.data(), end, number, base);
    if (error != std::errc{})
    {
        return fail(error == std::errc::result_out_of_range ? darwin_erange : darwin_einval);
    }
    if (negative)
    {
        number = 0ULL - number;
    }

    if (suffix != end)
    {
        // libutil examines just the first byte after the number, even in e.g. "2KiB".
        constexpr std::string_view units = "bkmgtpe";
        const char unit = (*suffix >= 'A' && *suffix <= 'Z') ? *suffix - 'A' + 'a' : *suffix;
        const auto power = units.find(unit);
        if (power == units.npos)
        {
            return fail(darwin_einval);
        }
        const auto shift = 10 * power;
        if (number > (std::numeric_limits<unsigned long long>::max() >> shift))
        {
            return fail(darwin_erange);
        }
        number <<= shift;
    }
    *output = number;
    return 0;
}

} // namespace logic_compat::libutil
