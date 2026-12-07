// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include "io_internal.hpp"
#include "standard_stream.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string_view>

namespace logic_compat::darwin
{
namespace
{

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
        const auto flags = format.find_first_not_of("-+ #0");
        if (flags == format.npos)
        {
            return false;
        }
        format.remove_prefix(flags);
        const auto skip_width = [&format]
        {
            if (format.starts_with('*'))
            {
                format.remove_prefix(1);
            }
            else
            {
                while (!format.empty() && format.front() >= '0' && format.front() <= '9')
                {
                    format.remove_prefix(1);
                }
            }
        };
        skip_width();
        if (format.starts_with('.'))
        {
            format.remove_prefix(1);
            skip_width();
        }
        bool integer_only = false;
        if (format.starts_with("ll") || format.starts_with("hh"))
        {
            format.remove_prefix(2);
            integer_only = true;
        }
        else if (!format.empty() && std::string_view("lhjzt").contains(format.front()))
        {
            format.remove_prefix(1);
            integer_only = true;
        }
        const std::string_view conversions = integer_only ? "diuoxX" : "diuoxXcs";
        if (format.empty() || !conversions.contains(format.front()))
        {
            return false;
        }
        format.remove_prefix(1);
    }
}

constexpr i32 darwin_efault = 14;

} // namespace

auto put_string(const char* text, void* stream) noexcept -> i32
{
    if (!stream)
    {
        *logic_compat_darwin_error() = darwin_efault;
        return EOF;
    }
    const char* bytes = text ? text : "(null)";
    const auto length = std::strlen(bytes);
    if (length > std::numeric_limits<i32>::max())
    {
        *logic_compat_darwin_error() = 84; // Darwin EOVERFLOW
        return EOF;
    }
    return write_stream(bytes, 1, length, stream) == length ? static_cast<i32>(length) : EOF;
}

auto put_line(const char* text) noexcept -> i32
{
    void* const stream = standard_output_pointer;
    const char* bytes = text ? text : "(null)";
    const auto length = std::strlen(bytes);
    lock_stream(stream);
    const auto result =
        write_stream(bytes, 1, length, stream) == length ? put_character('\n', stream) : EOF;
    unlock_stream(stream);
    return result;
}

auto put_stdout_character(i32 character) noexcept -> i32
{
    return put_character(character, standard_output_pointer);
}

auto vprint_stream(void* stream, const char* format, std::va_list arguments) noexcept -> i32
{
    if (!stream || !format)
    {
        *logic_compat_darwin_error() = darwin_efault;
        return EOF;
    }
    if (!supports_format(format))
    {
        *logic_compat_darwin_error() = darwin_einval;
        return EOF;
    }
    if (auto* file = StandardStream::lookup(stream))
    {
        return file->print(format, arguments);
    }
    const auto saved_errno = errno;
    const auto result = std::vfprintf(static_cast<std::FILE*>(stream), format, arguments);
    finish_io_call(saved_errno, result < 0);
    return result;
}

auto print_stream(void* stream, const char* format, ...) noexcept -> i32
{
    std::va_list arguments;
    va_start(arguments, format);
    const auto result = vprint_stream(stream, format, arguments);
    va_end(arguments);
    return result;
}

auto vprint_stdout(const char* format, std::va_list arguments) noexcept -> i32
{
    return vprint_stream(standard_output_pointer, format, arguments);
}

auto print_stdout(const char* format, ...) noexcept -> i32
{
    std::va_list arguments;
    va_start(arguments, format);
    const auto result = vprint_stdout(format, arguments);
    va_end(arguments);
    return result;
}

} // namespace logic_compat::darwin
