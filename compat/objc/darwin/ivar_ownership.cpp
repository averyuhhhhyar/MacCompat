// SPDX-License-Identifier: GPL-3.0-or-later
#include "ivar_ownership.hpp"

#include <algorithm>

namespace logic_compat::objc::darwin::detail
{
namespace
{
constexpr std::uint32_t ro_is_arc = 1U << 7;
constexpr std::uint32_t ro_has_weak_without_arc = 1U << 9;
constexpr std::size_t word = sizeof(void*);

bool object_type(std::string_view type)
{
    return type == "@" || type == "#" || type == "@?" ||
           (type.starts_with("@\"") && type.size() > 3 && type.find('"', 2) == type.size() - 1);
}

auto mark_words(std::span<const std::uint8_t> layout, logic_ivar_ownership ownership,
                std::uint32_t instance_start, std::uint32_t instance_size,
                std::span<IvarRecord> ivars) -> std::expected<void, std::string_view>
{
    // The first run starts at the first whole word declared by this class.
    std::size_t offset = (std::size_t{instance_start} + word - 1) & ~(word - 1);
    auto field = ivars.begin();
    for (const auto byte : layout)
    {
        if (byte == 0)
        {
            break;
        }
        offset += (byte >> 4) * word;
        const auto scan_end = offset + (byte & 15) * word;
        if (scan_end > instance_size)
        {
            return std::unexpected("ivar layout exceeds the declared instance size");
        }
        for (; offset < scan_end; offset += word)
        {
            while (field != ivars.end() && static_cast<std::size_t>(*field->offset) < offset)
            {
                ++field;
            }
            if (offset < word || field == ivars.end() ||
                static_cast<std::size_t>(*field->offset) != offset || field->size != word ||
                field->alignment < word || !object_type(field->type))
            {
                return std::unexpected("layout word does not identify a whole object ivar");
            }
            if (field->ownership != logic_ivar_unqualified)
            {
                return std::unexpected("overlapping strong and weak ivar layouts");
            }
            field->ownership = ownership;
            ++field;
        }
    }
    return {};
}
} // namespace

auto stage_ivar_ownership(std::uint32_t flags, std::uint32_t instance_start,
                          std::uint32_t instance_size, std::span<const std::uint8_t> strong,
                          std::span<const std::uint8_t> weak, std::span<const MethodRecord> methods,
                          std::span<IvarRecord> ivars) -> std::expected<void, std::string_view>
{
    if ((flags & ro_is_arc) == 0)
    {
        if (weak.size() > 1 || (flags & ro_has_weak_without_arc) != 0)
        {
            return std::unexpected("weak ivars in a non-ARC class are unsupported");
        }
        // Manual-reference-counted classes may have GC layout metadata.
        return {};
    }
    const bool has_layout = strong.size() > 1 || weak.size() > 1;
    if (!has_layout && std::ranges::none_of(ivars,
                                            [](const IvarRecord& ivar)
                                            {
                                                return object_type(ivar.type);
                                            }))
    {
        return {};
    }
    if (has_layout && std::ranges::none_of(methods,
                                           [](const MethodRecord& method)
                                           {
                                               return std::string_view(method.selector) ==
                                                      ".cxx_destruct";
                                           }))
    {
        return std::unexpected("managed ivar layout without a declared destructor");
    }
    std::size_t end = instance_start;
    for (const auto& ivar : ivars)
    {
        if (*ivar.offset < 0 || static_cast<std::size_t>(*ivar.offset) < end)
        {
            return std::unexpected("unordered or overlapping ivars in managed ivar layout");
        }
        end = static_cast<std::size_t>(*ivar.offset) + ivar.size;
        if (end > instance_size)
        {
            return std::unexpected("ivar extends beyond the declared instance size");
        }
    }
    if (auto result = mark_words(strong, logic_ivar_strong, instance_start, instance_size, ivars);
        !result)
    {
        return result;
    }
    if (auto result = mark_words(weak, logic_ivar_weak, instance_start, instance_size, ivars);
        !result)
    {
        return result;
    }
    for (auto& ivar : ivars)
    {
        if (ivar.ownership == logic_ivar_unqualified && object_type(ivar.type))
        {
            if (ivar.size != word || ivar.alignment < word ||
                *ivar.offset < static_cast<int>(word) ||
                static_cast<std::size_t>(*ivar.offset) % word != 0)
            {
                return std::unexpected("invalid unretained ARC object ivar");
            }
            ivar.ownership = logic_ivar_unsafe;
        }
    }
    return {};
}
} // namespace logic_compat::objc::darwin::detail
