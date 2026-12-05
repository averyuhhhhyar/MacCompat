// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/corefoundation/string.h>

#include "object_internal.hpp"
#include "string_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <string>
#include <string_view>
#include <utility>

namespace
{

using logic_compat::cf::detail::from_handle;
using logic_compat::cf::detail::Object;
using logic_compat::cf::detail::to_handle;

struct String final : Object
{
    explicit String(std::u16string value) : contents(std::move(value))
    {
    }
    std::u16string contents;
};

static_assert(sizeof(MaccompatCFIndex) == 8);
static_assert(sizeof(MaccompatCFStringEncoding) == 4);
constexpr std::size_t max_input_bytes = 1024 * 1024;

bool decode_utf8(std::string_view input, std::u16string& output)
{
    while (!input.empty())
    {
        const auto lead = static_cast<unsigned char>(input.front());
        if (lead < 0x80)
        {
            output.push_back(static_cast<char16_t>(lead));
            input.remove_prefix(1);
            continue;
        }
        if (lead < 0xc2 || lead > 0xf4)
        {
            return false;
        }
        const std::size_t width = lead < 0xe0 ? 2 : (lead < 0xf0 ? 3 : 4);
        if (input.size() < width)
        {
            return false;
        }
        std::uint32_t scalar = lead & (0x7fU >> width);
        for (std::size_t index = 1; index < width; ++index)
        {
            const auto next = static_cast<unsigned char>(input[index]);
            if ((next & 0xc0) != 0x80)
            {
                return false;
            }
            scalar = (scalar << 6) | (next & 0x3f);
        }
        if ((width == 3 && scalar < 0x800) || (width == 4 && scalar < 0x10000) ||
            (scalar >= 0xd800 && scalar <= 0xdfff) || scalar > 0x10ffff)
        {
            return false;
        }
        if (scalar < 0x10000)
        {
            output.push_back(static_cast<char16_t>(scalar));
        }
        else
        {
            scalar -= 0x10000;
            output.push_back(static_cast<char16_t>(0xd800 + (scalar >> 10)));
            output.push_back(static_cast<char16_t>(0xdc00 + (scalar & 0x3ff)));
        }
        input.remove_prefix(width);
    }
    return true;
}

} // namespace

MaccompatCFStringRef logic_compat_cf_string_create_with_c_string(MaccompatCFAllocatorRef allocator,
                                                                 const char* string,
                                                                 MaccompatCFStringEncoding encoding)
{
    if (allocator || !string || encoding != MACCOMPAT_CF_STRING_ENCODING_UTF8)
    {
        return nullptr;
    }
    std::size_t length = 0;
    while (length <= max_input_bytes && string[length] != '\0')
    {
        ++length;
    }
    if (length > max_input_bytes)
    {
        return nullptr;
    }
    try
    {
        std::u16string contents;
        if (!decode_utf8({string, length}, contents))
        {
            return nullptr;
        }
        return to_handle<MaccompatCFStringRef>(new String(std::move(contents)));
    }
    catch (const std::bad_alloc&)
    {
        return nullptr;
    }
}

MaccompatCFIndex logic_compat_cf_string_get_length(MaccompatCFStringRef string)
{
    if (!string)
    {
        std::abort();
    }
    return static_cast<MaccompatCFIndex>(from_handle<String>(string)->contents.size());
}

void logic_compat_cf_release(const void* object)
{
    if (!object)
    {
        std::abort();
    }
    static_cast<const Object*>(object)->release();
}

bool logic_compat::cf::detail::is_default_run_loop_mode(MaccompatCFStringRef string) noexcept
{
    return string && from_handle<String>(string)->contents == u"kCFRunLoopDefaultMode";
}
