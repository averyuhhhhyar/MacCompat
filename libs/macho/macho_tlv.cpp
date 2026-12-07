// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_tlv_internal.hpp"

#include <logic_compat/macho/binding.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace logic_compat::macho
{
namespace
{

template <typename Slot>
auto fixup_overlaps(const std::vector<Slot>& slots, u64 begin, u64 size) -> bool
{
    constexpr auto trailing_bytes = sizeof(uptr) - 1;
    const auto first = std::ranges::lower_bound(slots, begin - std::min<u64>(begin, trailing_bytes),
                                                {}, &Slot::location);
    return first != slots.end() && first->location < begin + size;
}

struct IntelTlvDescriptor
{
    uptr thunk;
    detail::IntelTlvStorage* storage;
    usize offset;
};

static_assert(sizeof(IntelTlvDescriptor) == 24 && offsetof(IntelTlvDescriptor, storage) == 8 &&
              offsetof(IntelTlvDescriptor, offset) == 16);

[[noreturn]] void tlv_bootstrap_marker() noexcept
{
    std::abort(); // dyld replaces the marker in each descriptor before running the image.
}

extern "C" void logic_compat_tlv_get_addr();

bool is_bootstrap_import(const ChainedImport& import)
{
    return import.symbol == "__tlv_bootstrap" && import.library_ordinal > 0 &&
           !import.weak_import && import.addend == 0;
}

} // namespace

auto intel_tlv_bootstrap_export() noexcept -> HostSymbol
{
    return host_function("__tlv_bootstrap", &tlv_bootstrap_marker);
}

extern "C" void* logic_compat_tlv_resolve(const void* descriptor) noexcept
{
    IntelTlvDescriptor record;
    std::memcpy(&record, descriptor, sizeof(record));
    return record.storage->address(record.offset);
}

auto detail::plan_intel_tlv(const Inspection& image, const MappedImage& mapping,
                            const ChainedFixups& fixups, u64& remaining_metadata)
    -> std::expected<std::optional<IntelTlvLayout>, ParseError>
{
    const auto marker = intel_tlv_bootstrap_export();
    auto result = inspect_intel_tlv_layout(image, mapping, marker.address);
    if (!result || !*result)
    {
        return result;
    }
    const auto& layout = **result;
    const auto metadata = layout.template_size + layout.descriptors.capacity() * sizeof(std::byte*);
    if (metadata > remaining_metadata)
    {
        return std::unexpected(ParseError{ErrorCode::dependency_limit, image.slice_offset,
                                          "graph thread-local storage exceeds metadata limit"});
    }
    remaining_metadata -= metadata;
    // ld64 can place zero-fill within the file-backed last page of __DATA. A
    // pending weak write there would change the initially zero block at install.
    for (const auto& segment : image.segments)
    {
        for (const auto& section : segment.sections)
        {
            if ((section.flags & 0xff) == 0x12 && section.size != 0)
            {
                const auto begin = section.address - mapping.guest_base();
                if (fixup_overlaps(fixups.binds, begin, section.size) ||
                    fixup_overlaps(fixups.rebases, begin, section.size))
                {
                    return std::unexpected(ParseError{ErrorCode::unsupported_fixups,
                                                      image.slice_offset,
                                                      "unexpected fixup in TLV zero-fill"});
                }
            }
        }
    }
    for (const auto* slot : layout.descriptors)
    {
        const auto location = static_cast<usize>(slot - mapping.host_base());
        const auto bind =
            std::ranges::lower_bound(fixups.binds, location, {}, &ChainedBind::location);
        if (bind == fixups.binds.end() || bind->location != location || bind->inline_addend != 0 ||
            !is_bootstrap_import(fixups.imports[bind->import_index]))
        {
            return std::unexpected(
                ParseError{ErrorCode::unsupported_binding, image.slice_offset,
                           "TLV descriptor needs a strong __tlv_bootstrap bind"});
        }
        // A pending classic weak write can still look like a zero key or offset here.
        const auto next = std::next(bind);
        const auto rebase =
            std::ranges::lower_bound(fixups.rebases, location, {}, &ChainedRebase::location);
        const auto end = location + sizeof(IntelTlvDescriptor);
        if ((next != fixups.binds.end() && next->location < end) ||
            (rebase != fixups.rebases.end() && rebase->location < end))
        {
            return std::unexpected(ParseError{ErrorCode::unsupported_fixups, image.slice_offset,
                                              "unexpected fixup in TLV descriptor"});
        }
    }
    return result;
}

auto detail::install_intel_tlv(const IntelTlvLayout& layout) -> std::unique_ptr<IntelTlvStorage>
{
    auto storage = std::make_unique<IntelTlvStorage>(
        std::span(layout.template_start, layout.template_size), layout.alignment);
    for (auto* slot : layout.descriptors)
    {
        IntelTlvDescriptor record;
        std::memcpy(&record, slot, sizeof(record));
        record.thunk = reinterpret_cast<uptr>(&logic_compat_tlv_get_addr);
        record.storage = storage.get();
        std::memcpy(slot, &record, sizeof(record));
    }
    return storage;
}

} // namespace logic_compat::macho
