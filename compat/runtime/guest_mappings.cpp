// SPDX-License-Identifier: GPL-3.0-or-later
#include "guest_mappings.hpp"

#include <logic_compat/byte_range.hpp>
#include <logic_compat/darwin/io.hpp>

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <mutex>
#include <new>

#include <sys/mman.h>
#include <unistd.h>

namespace logic_compat::runtime
{
namespace
{

constexpr usize intel_page_size = 4096;
constexpr uptr darwin_vm_max_address = 0x00007fffffe00000; // Intel MACH_VM_MAX_ADDRESS.
constexpr usize page_mask = intel_page_size - 1;
constexpr i32 darwin_read = 1, darwin_write = 2;
constexpr i32 darwin_map_private = 2, darwin_map_anon = 0x1000;
constexpr i32 darwin_einval = 22, darwin_enomem = 12, darwin_eacces = 13;
std::mutex mapping_mutex;
GuestMappings* active = nullptr;

int native_protection(i32 protection) noexcept
{
    switch (protection)
    {
    case 0:
        return PROT_NONE;
    case darwin_read:
        return PROT_READ;
    case darwin_read | darwin_write:
        return PROT_READ | PROT_WRITE;
    default:
        return -1;
    }
}

bool rounded_end(uptr begin, usize length, uptr& end) noexcept
{
    return (begin & page_mask) == 0 && !add_overflows(length, page_mask, end) &&
           !add_overflows(begin, end & ~page_mask, end);
}

int fail(i32 error) noexcept
{
    *logic_compat_darwin_error() = error;
    return -1;
}

bool dedicated_backtrace_pages(const macho::Segment& segment, const macho::Section& section)
{
    if (section.segment_name != segment.name || section.flags != 0 || section.size == 0 ||
        ((section.address | section.size) & page_mask) ||
        section.address < segment.virtual_address || section.file_offset < segment.file_offset)
    {
        return false;
    }
    const auto offset = section.address - segment.virtual_address;
    if (offset != section.file_offset - segment.file_offset ||
        !byte_range_fits(segment.file_size, offset, section.size))
    {
        return false;
    }
    return std::ranges::none_of(
        segment.sections,
        [&](const macho::Section& other)
        {
            u64 end;
            return &other != &section &&
                   (other.name == section.name ||
                    (other.size &&
                     (add_overflows(other.address, other.size, end) ||
                      (other.address < section.address + section.size && end > section.address))));
        });
}

} // namespace

bool GuestMappings::Range::contains(uptr start, uptr finish) const noexcept
{
    return start >= begin && finish <= end;
}

GuestMappings::GuestMappings(const macho::BoundGraph& graph)
{
    if (::sysconf(_SC_PAGESIZE) != intel_page_size)
    {
        return;
    }
    for (usize index = 0; index < graph.mappings().size(); ++index)
    {
        const auto& image = graph.mappings()[index];
        if (!image.host_base())
        {
            continue;
        }
        for (const auto& segment : graph.inspections()[index].segments)
        {
            if (segment.name != "__DATA" ||
                segment.initial_protection != (darwin_read | darwin_write) || segment.flags != 0 ||
                segment.file_offset == 0)
            {
                continue;
            }
            const auto section =
                std::ranges::find(segment.sections, "swift5_backtrace", &macho::Section::name);
            if (section != segment.sections.end() && dedicated_backtrace_pages(segment, *section))
            {
                const auto start = reinterpret_cast<uptr>(image.host_base() +
                                                          (section->address - image.guest_base()));
                image_pages_.push_back({{start, start + section->size}});
            }
        }
    }
    const std::scoped_lock lock(mapping_mutex);
    active = this;
}

GuestMappings::~GuestMappings()
{
    const std::scoped_lock lock(mapping_mutex);
    active = nullptr;
    for (const auto& [start, end] : anonymous_)
    {
        ::munmap(reinterpret_cast<void*>(start), end - start);
    }
    for (const auto& [pages, changed] : image_pages_)
    {
        if (changed)
        {
            ::mprotect(reinterpret_cast<void*>(pages.begin), pages.end - pages.begin,
                       PROT_READ | PROT_WRITE);
        }
    }
}

void* GuestMappings::map(void* address, usize length, i32 protection, i32 flags, i32 fd,
                         i64 offset) noexcept
{
    const auto prot = native_protection(protection);
    uptr size;
    const std::scoped_lock lock(mapping_mutex);
    if (!active || address || !length || !rounded_end(0, length, size) || prot < 0 ||
        flags != (darwin_map_private | darwin_map_anon) || fd != -1 || offset != 0)
    {
        fail(darwin_einval);
        return MAP_FAILED;
    }
    if (size >= darwin_vm_max_address)
    {
        fail(darwin_enomem);
        return MAP_FAILED;
    }
    const i32 saved_errno = errno;
    // Reserve the bookkeeping node before acquiring any guest pages.
    Extents pending;
    try
    {
        pending.emplace(0, 0);
    }
    catch (const std::bad_alloc&)
    {
        errno = saved_errno;
        fail(darwin_enomem);
        return MAP_FAILED;
    }
    void* result = ::mmap(nullptr, size, prot, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    darwin::finish_io_call(saved_errno, result == MAP_FAILED);
    if (result == MAP_FAILED)
    {
        return result;
    }
    const auto start = reinterpret_cast<uptr>(result);
    auto node = pending.extract(pending.begin());
    node.key() = start;
    node.mapped() = start + size;
    auto& ranges = active->anonymous_;
    const auto region = ranges.insert(std::move(node)).position;
    const auto right = std::next(region);
    if (right != ranges.end() && region->second == right->first)
    {
        region->second = right->second;
        ranges.erase(right);
    }
    if (region != ranges.begin())
    {
        const auto left = std::prev(region);
        if (left->second == start)
        {
            left->second = region->second;
            ranges.erase(region);
        }
    }
    return result;
}

auto GuestMappings::containing_extent(uptr begin, uptr end) noexcept -> Extents::iterator
{
    const auto next = anonymous_.upper_bound(begin);
    if (next != anonymous_.begin())
    {
        const auto region = std::prev(next);
        if (end <= region->second)
        {
            return region;
        }
    }
    return anonymous_.end();
}

i32 GuestMappings::protect(void* address, usize length, i32 protection) noexcept
{
    const auto start = reinterpret_cast<uptr>(address);
    const auto prot = native_protection(protection);
    uptr end;
    const std::scoped_lock lock(mapping_mutex);
    if (!active || prot < 0 || !rounded_end(start, length, end))
    {
        return fail(darwin_einval);
    }
    if (!length)
    {
        return 0;
    }
    ImagePages* borrowed = nullptr;
    if (active->containing_extent(start, end) == active->anonymous_.end())
    {
        auto image = std::ranges::find_if(active->image_pages_,
                                          [&](const ImagePages& region)
                                          {
                                              return region.pages.contains(start, end);
                                          });
        if (image == active->image_pages_.end())
        {
            return fail(darwin_enomem);
        }
        if (protection != darwin_read)
        {
            return fail(darwin_eacces);
        }
        borrowed = &*image;
    }
    const i32 saved_errno = errno;
    const auto result = ::mprotect(address, end - start, prot);
    darwin::finish_io_call(saved_errno, result != 0);
    if (result == 0 && borrowed)
    {
        borrowed->changed = true;
    }
    return result;
}

i32 GuestMappings::unmap(void* address, usize length) noexcept
{
    const auto start = reinterpret_cast<uptr>(address);
    uptr end;
    const std::scoped_lock lock(mapping_mutex);
    if (!active || !length || !rounded_end(start, length, end))
    {
        return fail(darwin_einval);
    }
    auto& ranges = active->anonymous_;
    const auto region = active->containing_extent(start, end);
    if (region == ranges.end())
    {
        return fail(darwin_einval);
    }
    const i32 saved_errno = errno;
    const bool split = region->first < start && end < region->second;
    if (split)
    {
        try
        {
            ranges.emplace(end, region->second);
        }
        catch (const std::bad_alloc&)
        {
            errno = saved_errno;
            return fail(darwin_enomem);
        }
    }
    const auto result = ::munmap(address, end - start);
    darwin::finish_io_call(saved_errno, result != 0);
    if (result != 0)
    {
        if (split)
        {
            ranges.erase(end);
        }
        return result;
    }
    if (start > region->first)
    {
        region->second = start;
    }
    else if (end < region->second)
    {
        auto suffix = ranges.extract(region);
        suffix.key() = end;
        ranges.insert(std::move(suffix));
    }
    else
    {
        ranges.erase(region);
    }
    return 0;
}

} // namespace logic_compat::runtime
