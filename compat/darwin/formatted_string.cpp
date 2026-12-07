// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include "io_internal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstdlib>
#include <cstring>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>

#include <xmmintrin.h>

namespace logic_compat::darwin
{
namespace
{

constexpr i32 darwin_enomem = 12;
constexpr i32 darwin_efault = 14;
constexpr i32 darwin_eoverflow = 84;
// Libc fails a call once the formatted length reaches INT_MAX.
constexpr i64 length_limit = std::numeric_limits<i32>::max();

enum class Length : u8
{
    none,
    character,
    short_integer,
    long_integer,
    long_long,
    maximum,
    size,
    pointer_difference,
    long_double,
};

// The types Intel Darwin gives the j, z and t modifiers (clang's x86_64-apple-macos type
// macros, xnu bsd/i386/_types.h). Each modifier is read as its own type: equal width does
// not make long and long long interchangeable, and Darwin's int64_t is long long.
using DarwinIntmax = long;
using DarwinUintmax = unsigned long;
using DarwinSize = unsigned long;
using DarwinSsize = long;
using DarwinPtrdiff = long;
using DarwinUnsignedPtrdiff = unsigned long;
static_assert(sizeof(long) == 8 && sizeof(long long) == 8);

struct Conversion
{
    bool left{};
    bool alternate{};
    bool zero{};
    char sign{};
    bool width_argument{};
    bool precision_argument{};
    i64 width{};
    i64 precision = -1;
    Length length = Length::none;
    char specifier{};
};

constexpr bool is_decimal_float(char specifier) noexcept
{
    return std::string_view("fFeE").contains(specifier);
}

// Libc's gdtoa reads the x87 rounding mode and computes with SSE doubles.
bool rounds_to_nearest() noexcept
{
    return std::fegetround() == FE_TONEAREST && _MM_GET_ROUNDING_MODE() == _MM_ROUND_NEAREST;
}

auto parse_number(std::string_view& format) noexcept -> i64
{
    i64 value = 0;
    while (!format.empty() && format.front() >= '0' && format.front() <= '9')
    {
        value = std::min(value * 10 + (format.front() - '0'), length_limit);
        format.remove_prefix(1);
    }
    return value;
}

// Accepts only conversions whose Darwin output this file reproduces. `format` starts after '%'.
auto parse_conversion(std::string_view& format) noexcept -> std::optional<Conversion>
{
    Conversion conversion;
    for (; !format.empty(); format.remove_prefix(1))
    {
        const auto flag = format.front();
        if (flag == '-')
        {
            conversion.left = true;
        }
        else if (flag == '#')
        {
            conversion.alternate = true;
        }
        else if (flag == '0')
        {
            conversion.zero = true;
        }
        else if (flag == '+')
        {
            conversion.sign = '+';
        }
        else if (flag == ' ')
        {
            conversion.sign = conversion.sign == '\0' ? ' ' : conversion.sign;
        }
        else
        {
            break;
        }
    }
    if (format.starts_with('*'))
    {
        conversion.width_argument = true;
        format.remove_prefix(1);
    }
    else
    {
        conversion.width = parse_number(format);
    }
    if (format.starts_with('.'))
    {
        format.remove_prefix(1);
        if (format.starts_with('*'))
        {
            conversion.precision_argument = true;
            conversion.precision = 0;
            format.remove_prefix(1);
        }
        else
        {
            conversion.precision = parse_number(format);
        }
    }
    if (format.starts_with("hh"))
    {
        conversion.length = Length::character;
        format.remove_prefix(2);
    }
    else if (format.starts_with("ll"))
    {
        conversion.length = Length::long_long;
        format.remove_prefix(2);
    }
    else if (const auto modifier =
                 std::string_view("hljztL").find(format.empty() ? '\0' : format.front());
             modifier != std::string_view::npos)
    {
        constexpr std::array lengths{
            Length::short_integer, Length::long_integer,       Length::maximum,
            Length::size,          Length::pointer_difference, Length::long_double};
        conversion.length = lengths[modifier];
        format.remove_prefix(1);
    }
    if (format.empty())
    {
        return std::nullopt;
    }
    conversion.specifier = format.front();
    format.remove_prefix(1);

    const auto specifier = conversion.specifier;
    const bool extended = conversion.length == Length::long_double;
    if (std::string_view("diuoxX").contains(specifier))
    {
        return extended ? std::nullopt : std::optional(conversion);
    }
    if (std::string_view("csp").contains(specifier))
    {
        return conversion.length == Length::none ? std::optional(conversion) : std::nullopt;
    }
    if (conversion.length != Length::none && !extended)
    {
        return std::nullopt;
    }
    if (is_decimal_float(specifier))
    {
        return conversion;
    }
    // Libc rounds a shortened hexadecimal significand on the next digit alone and, for one
    // precision, on a byte past its digits, so only the exact form is reproduced.
    if ((specifier == 'a' || specifier == 'A') && conversion.precision < 0)
    {
        return conversion;
    }
    return std::nullopt;
}

bool supports_format(std::string_view format) noexcept
{
    while (true)
    {
        const auto percent = format.find('%');
        if (percent == format.npos)
        {
            return true;
        }
        format.remove_prefix(percent + 1);
        if (format.starts_with('%'))
        {
            format.remove_prefix(1);
            continue;
        }
        const auto conversion = parse_conversion(format);
        if (!conversion)
        {
            return false;
        }
        // Decimal digits were compared with Libc's gdtoa in round-to-nearest only.
        if (is_decimal_float(conversion->specifier) && !rounds_to_nearest())
        {
            return false;
        }
    }
}

class Output
{
  public:
    // Keeps the first `capacity` bytes; the terminator is the caller's.
    Output(char* data, usize capacity) noexcept : data_(data), capacity_(capacity)
    {
    }
    Output() noexcept : growable_(true)
    {
    }
    Output(const Output&) = delete;
    Output& operator=(const Output&) = delete;
    ~Output()
    {
        if (growable_)
        {
            std::free(data_);
        }
    }

    void append(std::string_view text) noexcept
    {
        const auto count = room(text.size());
        if (count != 0)
        {
            std::memcpy(data_ + stored_, text.data(), count);
            stored_ += count;
        }
    }

    void fill(char byte, i64 count) noexcept
    {
        const auto stored = count > 0 ? room(static_cast<usize>(count)) : 0;
        if (stored != 0)
        {
            std::memset(data_ + stored_, byte, stored);
            stored_ += stored;
        }
    }

    // Storage for `size` more bytes and a terminator; false once allocation has failed.
    bool reserve(usize size) noexcept
    {
        return room(size) == size && !failed_;
    }

    auto stored() const noexcept -> usize
    {
        return stored_;
    }

    auto release() noexcept -> char*
    {
        data_[stored_] = '\0';
        growable_ = false;
        return data_;
    }

  private:
    auto room(usize size) noexcept -> usize
    {
        if (!growable_)
        {
            return std::min(size, capacity_ - stored_);
        }
        if (failed_)
        {
            return 0;
        }
        if (size > capacity_ - stored_ || !data_)
        {
            const auto capacity = std::max({capacity_ * 2, stored_ + size, usize{127}});
            auto* data = static_cast<char*>(std::realloc(data_, capacity + 1));
            if (!data)
            {
                failed_ = true;
                return 0;
            }
            data_ = data;
            capacity_ = capacity;
        }
        return size;
    }

    char* data_{};
    usize capacity_{};
    usize stored_{};
    bool growable_{};
    bool failed_{};
};

struct Field
{
    char sign{};
    std::string_view prefix{};
    std::string_view head{};
    i64 zeros{};
    std::string_view tail{};
    bool zero_padded{};
};

// Libc's order: blanks, sign, radix prefix, zero padding, the value, then left-adjusting blanks.
auto write_field(Output& output, const Conversion& conversion, const Field& field,
                 i64& total) noexcept -> bool
{
    const auto content =
        static_cast<i64>(field.head.size() + field.tail.size() + field.prefix.size()) +
        std::max<i64>(field.zeros, 0) + (field.sign != '\0' ? 1 : 0);
    const auto size = std::max(conversion.width, content);
    if (total + size >= length_limit)
    {
        return false;
    }
    total += size;
    const auto padding = size - content;
    if (!conversion.left && !field.zero_padded)
    {
        output.fill(' ', padding);
    }
    if (field.sign != '\0')
    {
        output.append({&field.sign, 1});
    }
    output.append(field.prefix);
    if (!conversion.left && field.zero_padded)
    {
        output.fill('0', padding);
    }
    output.append(field.head);
    output.fill('0', field.zeros);
    output.append(field.tail);
    if (conversion.left)
    {
        output.fill(' ', padding);
    }
    return true;
}

auto signed_argument(std::va_list* arguments, Length length) noexcept -> i64
{
    switch (length)
    {
    case Length::character:
        return static_cast<signed char>(va_arg(*arguments, int));
    case Length::short_integer:
        return static_cast<short>(va_arg(*arguments, int));
    case Length::long_integer:
        return va_arg(*arguments, long);
    case Length::long_long:
        return va_arg(*arguments, long long);
    case Length::maximum:
        return va_arg(*arguments, DarwinIntmax);
    case Length::size:
        return va_arg(*arguments, DarwinSsize);
    case Length::pointer_difference:
        return va_arg(*arguments, DarwinPtrdiff);
    case Length::none:
    case Length::long_double:
        break;
    }
    return va_arg(*arguments, int);
}

auto unsigned_argument(std::va_list* arguments, Length length) noexcept -> u64
{
    switch (length)
    {
    case Length::character:
        return static_cast<unsigned char>(va_arg(*arguments, int));
    case Length::short_integer:
        return static_cast<unsigned short>(va_arg(*arguments, int));
    case Length::long_integer:
        return va_arg(*arguments, unsigned long);
    case Length::long_long:
        return va_arg(*arguments, unsigned long long);
    case Length::maximum:
        return va_arg(*arguments, DarwinUintmax);
    case Length::size:
        return va_arg(*arguments, DarwinSize);
    case Length::pointer_difference:
        return va_arg(*arguments, DarwinUnsignedPtrdiff);
    case Length::none:
    case Length::long_double:
        break;
    }
    return va_arg(*arguments, unsigned);
}

auto write_integer(Output& output, const Conversion& conversion, std::va_list* arguments,
                   i64& total) noexcept -> bool
{
    const auto specifier = conversion.specifier;
    Field field;
    u64 value = 0;
    if (specifier == 'd' || specifier == 'i')
    {
        const auto argument = signed_argument(arguments, conversion.length);
        value = argument < 0 ? u64{0} - static_cast<u64>(argument) : static_cast<u64>(argument);
        field.sign = argument < 0 ? '-' : conversion.sign;
    }
    else if (specifier == 'p')
    {
        value = reinterpret_cast<uptr>(va_arg(*arguments, void*));
        field.prefix = "0x";
    }
    else
    {
        value = unsigned_argument(arguments, conversion.length);
        if (conversion.alternate && value != 0 && (specifier == 'x' || specifier == 'X'))
        {
            field.prefix = specifier == 'x' ? "0x" : "0X";
        }
    }

    const u64 base = specifier == 'o'                                           ? 8
                     : specifier == 'x' || specifier == 'X' || specifier == 'p' ? 16
                                                                                : 10;
    const std::string_view digits = specifier == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
    std::array<char, 24> text;
    auto first = text.size();
    const bool octal_prefix = conversion.alternate && base == 8;
    if (value != 0 || conversion.precision != 0 || octal_prefix)
    {
        do
        {
            text[--first] = digits[value % base];
            value /= base;
        } while (value != 0);
        if (octal_prefix && text[first] != '0')
        {
            text[--first] = '0';
        }
    }
    field.tail = std::string_view(text).substr(first);
    field.zeros = conversion.precision - static_cast<i64>(field.tail.size());
    field.zero_padded = conversion.zero && conversion.precision < 0;
    return write_field(output, conversion, field, total);
}

enum class FloatClass : u8
{
    zero,
    finite,
    infinite,
    not_a_number,
};

// A finite value is significand * 2^(exponent - 63) with the top significand bit set.
struct FloatParts
{
    bool negative{};
    FloatClass kind = FloatClass::zero;
    u64 significand{};
    i32 exponent{};
};

// Libc compares a subnormal double with zero before formatting it, and that SSE comparison
// holds while MXCSR.DAZ is set. The x87 long double has no such mode.
constexpr u32 denormals_are_zero = 0x0040;

auto decompose(double value) noexcept -> FloatParts
{
    const auto bits = std::bit_cast<u64>(value);
    const auto exponent = static_cast<i32>((bits >> 52) & 0x7ff);
    const auto fraction = bits & ((u64{1} << 52) - 1);
    FloatParts parts{.negative = (bits >> 63) != 0};
    if (exponent == 0x7ff)
    {
        parts.kind = fraction == 0 ? FloatClass::infinite : FloatClass::not_a_number;
    }
    else if (exponent != 0)
    {
        parts = {parts.negative, FloatClass::finite, (u64{1} << 63) | (fraction << 11),
                 exponent - 1023};
    }
    else if (fraction != 0 && (_mm_getcsr() & denormals_are_zero) == 0)
    {
        const auto shift = std::countl_zero(fraction);
        parts = {parts.negative, FloatClass::finite, fraction << shift, -1011 - shift};
    }
    return parts;
}

struct ExtendedBits
{
    u64 significand{};
    u16 sign_exponent{};
};

auto extended_bits(const long double& value) noexcept -> ExtendedBits
{
    ExtendedBits bits;
    std::memcpy(&bits.significand, &value, sizeof(bits.significand));
    std::memcpy(&bits.sign_exponent, reinterpret_cast<const char*>(&value) + 8,
                sizeof(bits.sign_exponent));
    return bits;
}

// Encodings the x87 rejects (integer bit clear with a nonzero exponent) become NaN, and a
// pseudo-denormal keeps its x87 value; Libc's classification of both is undetermined.
auto decompose(const long double& value) noexcept -> FloatParts
{
    const auto bits = extended_bits(value);
    const auto exponent = static_cast<i32>(bits.sign_exponent & 0x7fff);
    const bool integer_bit = (bits.significand >> 63) != 0;
    FloatParts parts{.negative = (bits.sign_exponent >> 15) != 0};
    if (exponent == 0)
    {
        if (bits.significand != 0)
        {
            const auto shift = std::countl_zero(bits.significand);
            parts = {parts.negative, FloatClass::finite, bits.significand << shift, -16382 - shift};
        }
    }
    else if (!integer_bit)
    {
        parts.kind = FloatClass::not_a_number;
    }
    else if (exponent != 0x7fff)
    {
        parts = {parts.negative, FloatClass::finite, bits.significand, exponent - 16383};
    }
    else
    {
        parts.kind = (bits.significand << 1) == 0 ? FloatClass::infinite : FloatClass::not_a_number;
    }
    return parts;
}

// The x87 value of a zero or finite encoding, without its sign.
auto magnitude(const long double& value) noexcept -> long double
{
    auto bits = extended_bits(value);
    bits.sign_exponent &= 0x7fff;
    if (bits.sign_exponent == 0 && (bits.significand >> 63) != 0)
    {
        bits.sign_exponent = 1;
    }
    long double result = 0;
    std::memcpy(&result, &bits.significand, sizeof(bits.significand));
    std::memcpy(reinterpret_cast<char*>(&result) + 8, &bits.sign_exponent,
                sizeof(bits.sign_exponent));
    return result;
}

struct HexText
{
    std::array<char, 32> text{};
    usize size{};
};

// Libc normalizes every finite value, subnormals included: a double leads with 1 and an
// 80-bit long double with the top four significand bits.
auto hexadecimal(const FloatParts& parts, const Conversion& conversion) noexcept -> HexText
{
    const bool upper = conversion.specifier == 'A';
    const bool extended = conversion.length == Length::long_double;
    const std::string_view digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    u64 lead = 0;
    u64 fraction = 0;
    i32 exponent = 0;
    if (parts.kind == FloatClass::finite)
    {
        lead = extended ? parts.significand >> 60 : 1;
        fraction = extended ? parts.significand << 4 : parts.significand << 1;
        exponent = extended ? parts.exponent - 3 : parts.exponent;
    }
    HexText result;
    auto* next = result.text.data();
    *next++ = digits[lead];
    if (fraction != 0 || conversion.alternate)
    {
        *next++ = '.';
    }
    for (; fraction != 0; fraction <<= 4)
    {
        *next++ = digits[fraction >> 60];
    }
    *next++ = upper ? 'P' : 'p';
    *next++ = exponent < 0 ? '-' : '+';
    next = std::to_chars(next, result.text.data() + result.text.size(), std::abs(exponent)).ptr;
    result.size = static_cast<usize>(next - result.text.data());
    return result;
}

struct FreeDeleter
{
    void operator()(char* memory) const noexcept
    {
        std::free(memory);
    }
};

// Every finite long double is exact within this many decimal digits; Libc pads a longer
// precision with zeros.
constexpr i64 exact_decimal_digits = 16500;

template <std::floating_point Float>
auto write_decimal(Output& output, const Conversion& conversion, Field& field, Float value,
                   i32 binary_exponent, i64& total) noexcept -> std::expected<void, i32>
{
    const bool fixed = conversion.specifier == 'f' || conversion.specifier == 'F';
    const auto precision = conversion.precision < 0 ? 6 : conversion.precision;
    const auto host_precision = std::min(precision, exact_decimal_digits);
    const auto integer_digits =
        fixed && binary_exponent > 0 ? (i64{binary_exponent} + 1) * 30103 / 100000 + 2 : 2;
    const auto capacity = static_cast<usize>(integer_digits + host_precision + 8);

    std::array<char, 400> local;
    std::unique_ptr<char, FreeDeleter> heap;
    auto* text = local.data();
    if (capacity > local.size())
    {
        heap.reset(static_cast<char*>(std::malloc(capacity)));
        if (!heap)
        {
            return std::unexpected(darwin_enomem);
        }
        text = heap.get();
    }
    const auto converted =
        std::to_chars(text, text + capacity, value,
                      fixed ? std::chars_format::fixed : std::chars_format::scientific,
                      static_cast<int>(host_precision));
    if (converted.ec != std::errc{})
    {
        return std::unexpected(darwin_enomem);
    }
    std::string_view body(text, static_cast<usize>(converted.ptr - text));
    if (const auto exponent = fixed ? body.npos : body.find('e'); exponent != body.npos)
    {
        text[exponent] = conversion.specifier;
        field.tail = body.substr(exponent);
        body = body.substr(0, exponent);
    }
    field.head = body;
    field.zeros = precision - host_precision;
    field.zero_padded = conversion.zero;
    const std::array<char, 2> pointed{body.front(), '.'};
    if (conversion.alternate && precision == 0)
    {
        if (fixed)
        {
            field.tail = ".";
        }
        else
        {
            field.head = std::string_view(pointed.data(), pointed.size());
        }
    }
    if (!write_field(output, conversion, field, total))
    {
        return std::unexpected(darwin_eoverflow);
    }
    return {};
}

auto write_float(Output& output, const Conversion& conversion, std::va_list* arguments,
                 i64& total) noexcept -> std::expected<void, i32>
{
    const bool extended = conversion.length == Length::long_double;
    const long double wide = extended ? va_arg(*arguments, long double) : 0.0L;
    const double narrow = extended ? 0.0 : va_arg(*arguments, double);
    const auto parts = extended ? decompose(wide) : decompose(narrow);
    const bool upper = conversion.specifier < 'a';

    Field field;
    HexText hex;
    if (parts.kind == FloatClass::not_a_number)
    {
        // Libc prints no sign for a NaN, not even a requested '+' or blank.
        field.head = upper ? "NAN" : "nan";
    }
    else if (parts.kind == FloatClass::infinite)
    {
        field.sign = parts.negative ? '-' : conversion.sign;
        field.head = upper ? "INF" : "inf";
    }
    else if (conversion.specifier == 'a' || conversion.specifier == 'A')
    {
        hex = hexadecimal(parts, conversion);
        field.sign = parts.negative ? '-' : conversion.sign;
        field.prefix = upper ? "0X" : "0x";
        field.head = std::string_view(hex.text.data(), hex.size);
        field.zero_padded = conversion.zero;
    }
    else
    {
        field.sign = parts.negative ? '-' : conversion.sign;
        return extended ? write_decimal(output, conversion, field, magnitude(wide), parts.exponent,
                                        total)
                        : write_decimal(output, conversion, field,
                                        parts.kind == FloatClass::zero ? 0.0 : std::fabs(narrow),
                                        parts.exponent, total);
    }
    if (!write_field(output, conversion, field, total))
    {
        return std::unexpected(darwin_eoverflow);
    }
    return {};
}

// `format` has passed supports_format. The error is a Darwin errno, or 0 to leave errno alone.
auto render(Output& output, std::string_view format, std::va_list* arguments) noexcept
    -> std::expected<i32, i32>
{
    i64 total = 0;
    while (!format.empty())
    {
        const bool escaped = format.starts_with("%%");
        if (escaped || format.front() != '%')
        {
            const auto literal = escaped ? format.substr(1, 1) : format.substr(0, format.find('%'));
            if (total + static_cast<i64>(literal.size()) >= length_limit)
            {
                return std::unexpected(darwin_eoverflow);
            }
            total += static_cast<i64>(literal.size());
            output.append(literal);
            format.remove_prefix(literal.size() + (escaped ? 1 : 0));
            continue;
        }
        format.remove_prefix(1);
        auto conversion = *parse_conversion(format);
        if (conversion.width_argument)
        {
            conversion.width = va_arg(*arguments, int);
            if (conversion.width < 0)
            {
                conversion.left = true;
                conversion.width = -conversion.width;
            }
        }
        if (conversion.precision_argument)
        {
            conversion.precision = std::max(va_arg(*arguments, int), -1);
        }

        const auto specifier = conversion.specifier;
        bool written = true;
        if (specifier == 'c')
        {
            const auto character = static_cast<char>(va_arg(*arguments, int));
            written = write_field(output, conversion,
                                  {.head = {&character, 1}, .zero_padded = conversion.zero}, total);
        }
        else if (specifier == 's')
        {
            // ISO C lets va_arg read a pointer to any character type as a pointer to void,
            // which covers char*, const char* and the unsigned and signed variants alike.
            const auto* text = static_cast<const char*>(va_arg(*arguments, void*));
            text = text ? text : "(null)";
            const auto size = conversion.precision < 0
                                  ? std::strlen(text)
                                  : ::strnlen(text, static_cast<usize>(conversion.precision));
            if (size >= static_cast<usize>(length_limit))
            {
                return std::unexpected(0);
            }
            written = write_field(output, conversion,
                                  {.head = {text, size}, .zero_padded = conversion.zero}, total);
        }
        else if (std::string_view("diuoxXp").contains(specifier))
        {
            written = write_integer(output, conversion, arguments, total);
        }
        else if (const auto result = write_float(output, conversion, arguments, total); !result)
        {
            return std::unexpected(result.error());
        }
        if (!written)
        {
            return std::unexpected(darwin_eoverflow);
        }
    }
    return static_cast<i32>(total);
}

} // namespace

auto vprint_string(char* buffer, usize size, const char* format, std::va_list arguments) noexcept
    -> i32
{
    if (!format || (!buffer && size != 0))
    {
        *logic_compat_darwin_error() = darwin_efault;
        return -1;
    }
    if (!supports_format(format))
    {
        if (size != 0)
        {
            buffer[0] = '\0';
        }
        *logic_compat_darwin_error() = darwin_einval;
        return -1;
    }
    // Intel Libc clamps a larger size to INT_MAX characters instead of failing.
    Output output(buffer, size == 0 ? 0 : std::min(size - 1, static_cast<usize>(length_limit)));
    std::va_list consumed;
    va_copy(consumed, arguments);
    const auto result = render(output, format, &consumed);
    va_end(consumed);
    if (size != 0)
    {
        buffer[output.stored()] = '\0';
    }
    if (!result)
    {
        if (result.error() != 0)
        {
            *logic_compat_darwin_error() = result.error();
        }
        return -1;
    }
    return *result;
}

auto print_string(char* buffer, usize size, const char* format, ...) noexcept -> i32
{
    std::va_list arguments;
    va_start(arguments, format);
    const auto result = vprint_string(buffer, size, format, arguments);
    va_end(arguments);
    return result;
}

auto vprint_allocated_string(char** result, const char* format, std::va_list arguments) noexcept
    -> i32
{
    if (!result || !format)
    {
        if (result)
        {
            *result = nullptr;
        }
        *logic_compat_darwin_error() = darwin_efault;
        return -1;
    }
    *result = nullptr;
    if (!supports_format(format))
    {
        *logic_compat_darwin_error() = darwin_einval;
        return -1;
    }
    Output output;
    std::va_list consumed;
    va_copy(consumed, arguments);
    const auto length = render(output, format, &consumed);
    va_end(consumed);
    // Libc reports every failure of the allocating forms as ENOMEM.
    if (!length || !output.reserve(0))
    {
        *logic_compat_darwin_error() = darwin_enomem;
        return -1;
    }
    *result = output.release();
    return *length;
}

auto print_allocated_string(char** result, const char* format, ...) noexcept -> i32
{
    std::va_list arguments;
    va_start(arguments, format);
    const auto length = vprint_allocated_string(result, format, arguments);
    va_end(arguments);
    return length;
}

} // namespace logic_compat::darwin
