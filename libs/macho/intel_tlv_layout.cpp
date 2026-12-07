// SPDX-License-Identifier: GPL-3.0-or-later
#include "intel_tlv_layout.hpp"

#include <logic_compat/byte_range.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <span>

namespace logic_compat::macho::detail
{
namespace
{

constexpr u32 mh_has_tlv_descriptors = 0x00800000;
constexpr u32 tlv_regular = 0x11;
constexpr u32 tlv_zerofill = 0x12;
constexpr u32 tlv_variables = 0x13;
constexpr u32 tlv_variable_pointers = 0x14;
constexpr u32 tlv_init_pointers = 0x15;
constexpr u32 vm_read = 1, vm_write = 2, vm_execute = 4;
constexpr u32 sg_read_only = 0x10;
constexpr u32 max_alignment_exponent = 12;
constexpr usize max_template_bytes = 16 * 1024 * 1024;
constexpr usize max_tlv_sections = 1024;
constexpr usize max_descriptors = 65536;
using Descriptor = std::array<u64, 3>; // thunk, key, template-relative offset
static_assert(sizeof(Descriptor) == 24);

u32 section_type(const Section& section)
{
    return section.flags & 0xff;
}

bool is_template(const Section& section)
{
    return section_type(section) == tlv_regular || section_type(section) == tlv_zerofill;
}

u64 section_end(const Section* section)
{
    return section->address + section->size;
}

auto validate_section(const Inspection& image, const MappedImage& mapping, const Segment& segment,
                      const Section& section) -> std::expected<void, ParseError>
{
    const auto file_offset = image.slice_offset + section.file_offset;
    const auto malformed = [&](const char* message)
    {
        return std::unexpected(ParseError{ErrorCode::malformed, file_offset, message});
    };
    const bool descriptors = section_type(section) == tlv_variables;
    if (!mapping.host_base() || section.segment_name != segment.name ||
        section.address < segment.virtual_address || section.address < mapping.guest_base() ||
        !byte_range_fits(segment.virtual_size, section.address - segment.virtual_address,
                         section.size) ||
        !byte_range_fits(mapping.size(), section.address - mapping.guest_base(), section.size))
    {
        return malformed("TLV section lies outside its mapped segment");
    }
    if ((segment.initial_protection & (vm_read | vm_execute)) != vm_read ||
        (descriptors &&
         ((segment.initial_protection & vm_write) == 0 || (segment.flags & sg_read_only) != 0)))
    {
        return malformed("invalid TLV section protections");
    }
    if (section.alignment > max_alignment_exponent || section.relocation_count != 0)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_binding, file_offset,
                                          "unsupported TLV section alignment or relocations"});
    }
    const usize alignment = usize{1} << section.alignment;
    const auto* start = mapping.host_base() + (section.address - mapping.guest_base());
    if (section.address % alignment != 0 || reinterpret_cast<uptr>(start) % alignment != 0 ||
        (descriptors && (section.address % alignof(u64) != 0 ||
                         reinterpret_cast<uptr>(start) % alignof(u64) != 0 ||
                         section.size % sizeof(Descriptor) != 0)))
    {
        return malformed("invalid TLV section alignment or descriptor size");
    }
    if (section_type(section) == tlv_zerofill)
    {
        if (section.has_file_contents || section.file_offset != 0)
        {
            return malformed("TLV zerofill section declares file contents");
        }
    }
    else
    {
        const auto offset = section.address - segment.virtual_address;
        if (!section.has_file_contents || section.file_offset < segment.file_offset ||
            section.file_offset - segment.file_offset != offset ||
            !byte_range_fits(segment.file_size, offset, section.size) ||
            !byte_range_fits(image.slice_size, section.file_offset, section.size))
        {
            return malformed("TLV section is outside its file backing");
        }
    }
    return {};
}

bool intersects(u64 begin, u64 size, u64 other_begin, u64 other_size)
{
    return begin < other_begin ? other_begin - begin < size : begin - other_begin < other_size;
}

auto check_ordinary_sections(const Inspection& image, const std::vector<const Section*>& sorted,
                             u64 template_address, usize template_size)
    -> std::expected<void, ParseError>
{
    for (const auto& segment : image.segments)
    {
        for (const auto& section : segment.sections)
        {
            if (section.size == 0 || is_template(section) || section_type(section) == tlv_variables)
            {
                continue;
            }
            const auto next = std::ranges::upper_bound(sorted, section.address, {}, section_end);
            if (intersects(template_address, template_size, section.address, section.size) ||
                (next != sorted.end() &&
                 intersects((*next)->address, (*next)->size, section.address, section.size)))
            {
                return std::unexpected(ParseError{ErrorCode::malformed,
                                                  image.slice_offset + section.file_offset,
                                                  "another section overlaps the TLV layout"});
            }
        }
    }
    return {};
}

} // namespace

auto inspect_intel_tlv_layout(const Inspection& image, const MappedImage& mapping,
                              uptr bootstrap_address)
    -> std::expected<std::optional<IntelTlvLayout>, ParseError>
{
    const auto reject = [&](ErrorCode code, const char* message)
    {
        return std::unexpected(ParseError{code, image.slice_offset, message});
    };
    std::vector<const Section*> sections;
    const bool declares_descriptors = (image.flags & mh_has_tlv_descriptors) != 0;
    bool has_descriptor_section = false;
    usize descriptor_count = 0;
    const Segment* template_segment = nullptr;
    u64 template_address = 0, template_end = 0;
    usize alignment = 1;
    for (const auto& segment : image.segments)
    {
        for (const auto& section : segment.sections)
        {
            const auto type = section_type(section);
            has_descriptor_section |= type == tlv_variables;
            if (type < tlv_regular || type > tlv_init_pointers ||
                (section.size == 0 && !is_template(section)) ||
                (is_template(section) && !declares_descriptors))
            {
                continue;
            }
            if (type == tlv_variable_pointers || type == tlv_init_pointers)
            {
                return reject(ErrorCode::unsupported_binding,
                              type == tlv_init_pointers
                                  ? "TLV initializer functions are unsupported"
                                  : "cross-image TLV pointers are unsupported");
            }
            if (const auto valid = validate_section(image, mapping, segment, section); !valid)
            {
                return std::unexpected(valid.error());
            }
            if (section.size != 0)
            {
                if (sections.size() == max_tlv_sections)
                {
                    return reject(ErrorCode::unsupported_binding,
                                  "TLV section count exceeds limit");
                }
                sections.push_back(&section);
            }
            if (type == tlv_variables)
            {
                const auto count = section.size / sizeof(Descriptor);
                if (count > max_descriptors - descriptor_count)
                {
                    return reject(ErrorCode::unsupported_binding,
                                  "TLV descriptor count exceeds limit");
                }
                descriptor_count += count;
                continue;
            }

            const usize section_alignment = usize{1} << section.alignment;
            if (!template_segment)
            {
                template_segment = &segment;
                template_address = section.address;
            }
            else if (template_segment != &segment || section.address < template_end ||
                     section.address - template_end >= section_alignment)
            {
                return reject(ErrorCode::malformed,
                              "TLV template sections overlap or are not contiguous");
            }
            template_end = section.address + section.size;
            if (template_end - template_address > max_template_bytes)
            {
                return reject(ErrorCode::unsupported_binding, "TLV template size exceeds limit");
            }
            alignment = std::max(alignment, section_alignment);
        }
    }
    if (has_descriptor_section != declares_descriptors)
    {
        return reject(ErrorCode::malformed,
                      "MH_HAS_TLV_DESCRIPTORS does not match descriptor sections");
    }
    if (sections.empty())
    {
        return std::nullopt;
    }
    if (descriptor_count == 0 || template_end == template_address)
    {
        return reject(ErrorCode::malformed,
                      "TLV image needs both descriptors and template storage");
    }

    const usize template_size = template_end - template_address;
    std::ranges::sort(sections, {}, &Section::address);
    u64 previous_end = 0;
    for (const auto* section : sections)
    {
        if (section->address < previous_end ||
            (!is_template(*section) &&
             intersects(template_address, template_size, section->address, section->size)))
        {
            return reject(ErrorCode::malformed, "overlapping TLV sections");
        }
        previous_end = section->address + section->size;
    }
    if (const auto valid =
            check_ordinary_sections(image, sections, template_address, template_size);
        !valid)
    {
        return std::unexpected(valid.error());
    }

    IntelTlvLayout layout{mapping.host_base() + (template_address - mapping.guest_base()),
                          template_size,
                          alignment,
                          {}};
    layout.descriptors.reserve(descriptor_count);
    for (const auto* section : sections)
    {
        auto* const start = mapping.host_base() + (section->address - mapping.guest_base());
        if (section_type(*section) == tlv_zerofill)
        {
            // ld64 may include BSS in the segment's last file-backed page.
            if (std::ranges::any_of(std::span(start, section->size),
                                    [](std::byte b)
                                    {
                                        return b != std::byte{0};
                                    }))
            {
                return reject(ErrorCode::malformed, "nonzero mapped bytes in TLV zerofill section");
            }
        }
        else if (section_type(*section) == tlv_variables)
        {
            for (usize offset = 0; offset < section->size; offset += sizeof(Descriptor))
            {
                auto* const slot = start + offset;
                Descriptor descriptor;
                std::memcpy(descriptor.data(), slot, sizeof(descriptor));
                const auto [thunk, key, variable_offset] = descriptor;
                if (thunk == 0 || thunk != bootstrap_address || key != 0 ||
                    variable_offset >= template_size)
                {
                    return std::unexpected(ParseError{
                        ErrorCode::malformed, image.slice_offset + section->file_offset + offset,
                        "invalid TLV descriptor thunk, key or offset"});
                }
                const auto address = template_address + variable_offset;
                const auto variable = std::ranges::upper_bound(sections, address, {}, section_end);
                if (variable == sections.end() || (*variable)->address > address ||
                    !is_template(**variable))
                {
                    return reject(ErrorCode::malformed,
                                  "TLV descriptor offset is in template padding");
                }
                layout.descriptors.push_back(slot);
            }
        }
    }
    return layout;
}

} // namespace logic_compat::macho::detail
