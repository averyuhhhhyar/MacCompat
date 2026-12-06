// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_initializers_internal.hpp"

#include <logic_compat/byte_range.hpp>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <utility>

namespace logic_compat::macho::detail
{
namespace
{

constexpr std::uint32_t section_type_mask = 0xff;
constexpr std::uint32_t mod_init_func_pointers = 0x09;
constexpr std::uint32_t init_func_offsets = 0x16;
constexpr std::size_t max_initializers = 65536;
constexpr std::uint32_t vm_read = 1;
constexpr std::uint32_t vm_write = 2;
constexpr std::uint32_t vm_execute = 4;

template <typename Fixup>
bool overlaps_fixup(const std::vector<Fixup>& fixups, std::uint64_t offset, std::uint64_t size)
{
    constexpr std::uint64_t slot_width = 8;
    const auto first = offset < slot_width ? 0 : offset - (slot_width - 1);
    const auto slot = std::ranges::lower_bound(fixups, first, {}, &Fixup::location);
    return slot != fixups.end() && slot->location < offset + size;
}

} // namespace

std::expected<void, ParseError> append_initializers(std::vector<Initializer>& plan,
                                                    std::size_t image_index,
                                                    const Inspection& image,
                                                    const MappedImage& mapping,
                                                    const ChainedFixups& fixups)
{
    if (image.has_legacy_initializer)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_initializer, image.slice_offset,
                                          "LC_ROUTINES initializers are unsupported"});
    }
    const auto guest_base = mapping.guest_base();
    std::vector<std::pair<std::uint64_t, std::uint64_t>> executable_ranges;
    for (const auto& segment : image.segments)
    {
        if ((segment.initial_protection & vm_execute) != 0 && segment.file_size != 0)
        {
            const auto begin = segment.virtual_address - guest_base;
            executable_ranges.emplace_back(begin, begin + segment.file_size);
        }
    }
    std::ranges::sort(executable_ranges);

    // dyld visits all pointer sections before any offset sections.
    for (const auto section_type : {mod_init_func_pointers, init_func_offsets})
    {
        const bool is_pointer = section_type == mod_init_func_pointers;
        const std::uint64_t width = is_pointer ? 8 : 4;
        for (const auto& segment : image.segments)
        {
            for (const auto& section : segment.sections)
            {
                if ((section.flags & section_type_mask) != section_type || section.size == 0)
                {
                    continue;
                }
                const auto file_offset = image.slice_offset + section.file_offset;
                const auto malformed = [&](const char* message)
                {
                    return std::unexpected(ParseError{ErrorCode::malformed, file_offset, message});
                };
                if (section.segment_name != segment.name ||
                    section.address < segment.virtual_address || section.address < guest_base ||
                    !section.has_file_contents || section.address % width != 0 ||
                    section.size % width != 0 || (segment.initial_protection & vm_read) == 0 ||
                    (!is_pointer && (segment.initial_protection & vm_write) != 0))
                {
                    return malformed("invalid initializer section alignment, size or protection");
                }
                const auto segment_offset = section.address - segment.virtual_address;
                const auto offset = section.address - guest_base;
                if (!byte_range_fits(segment.file_size, segment_offset, section.size) ||
                    section.file_offset != segment.file_offset + segment_offset ||
                    !byte_range_fits(mapping.size(), offset, section.size))
                {
                    return malformed("initializer section is outside its file-backed segment");
                }
                if (section.size / width > max_initializers - plan.size())
                {
                    return std::unexpected(ParseError{ErrorCode::unsupported_initializer,
                                                      file_offset,
                                                      "initializer count exceeds limit"});
                }
                if (!is_pointer && (overlaps_fixup(fixups.rebases, offset, section.size) ||
                                    overlaps_fixup(fixups.binds, offset, section.size)))
                {
                    return malformed("initializer offset table overlaps a chained fixup");
                }
                auto rebase =
                    std::ranges::lower_bound(fixups.rebases, offset, {}, &ChainedRebase::location);
                for (std::uint64_t position = 0; position < section.size; position += width)
                {
                    const auto location = offset + position;
                    const auto* slot = mapping.host_base() + location;
                    std::uint64_t target = 0;
                    if (is_pointer)
                    {
                        if (rebase == fixups.rebases.end() || rebase->location != location)
                        {
                            return malformed("initializer pointer has no local chained rebase");
                        }
                        if (rebase->high8 != 0)
                        {
                            return malformed("initializer pointer has a nonzero high byte");
                        }
                        target = rebase->target;
                        ++rebase;
                    }
                    else
                    {
                        std::uint32_t value = 0;
                        std::memcpy(&value, slot, sizeof(value));
                        target = value;
                    }
                    const auto upper =
                        std::ranges::upper_bound(executable_ranges, target, {},
                                                 &std::pair<std::uint64_t, std::uint64_t>::first);
                    if (upper == executable_ranges.begin() || target >= std::prev(upper)->second)
                    {
                        return malformed(
                            "initializer target is outside file-backed executable segments");
                    }
                    if (is_pointer)
                    {
                        std::uintptr_t actual = 0;
                        std::memcpy(&actual, slot, sizeof(actual));
                        const auto expected =
                            reinterpret_cast<std::uintptr_t>(mapping.host_base() + target);
                        if (actual != expected)
                        {
                            return malformed("initializer pointer does not match its local rebase");
                        }
                    }
                    plan.push_back({image_index, target,
                                    is_pointer ? InitializerKind::function_pointer
                                               : InitializerKind::image_offset});
                }
            }
        }
    }
    return {};
}

} // namespace logic_compat::macho::detail
