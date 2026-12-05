// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/mapping.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <limits>
#include <system_error>
#include <utility>

#include <sys/mman.h>
#include <unistd.h>

namespace logic_compat::macho
{
namespace
{

constexpr std::uint32_t vm_read = 1;
constexpr std::uint32_t vm_write = 2;
constexpr std::uint32_t vm_execute = 4;
constexpr auto vm_access = vm_read | vm_write | vm_execute;
constexpr std::uint32_t supported_flags = 0x04 | 0x10; // SG_NORELOC | SG_READ_ONLY
constexpr std::uint64_t max_image_span = 512 * 1024 * 1024;

struct Region
{
    const Segment* segment;
    std::uint64_t end;
};

int native_protection(std::uint32_t protection)
{
    return ((protection & vm_read) ? PROT_READ : 0) | ((protection & vm_write) ? PROT_WRITE : 0) |
           ((protection & vm_execute) ? PROT_EXEC : 0);
}

std::unexpected<ParseError> os_failure(std::uint64_t offset, const char* operation, int error)
{
    return std::unexpected(
        ParseError{ErrorCode::mapping_failed, offset,
                   std::string(operation) + ": " + std::generic_category().message(error)});
}

} // namespace

MappedImage::MappedImage(std::byte* base, std::uint64_t guest_base, std::size_t size) noexcept
    : base_(base), guest_base_(guest_base), size_(size)
{
}

MappedImage::~MappedImage()
{
    unmap();
}

MappedImage::MappedImage(MappedImage&& other) noexcept
    : base_(std::exchange(other.base_, nullptr)), guest_base_(std::exchange(other.guest_base_, 0)),
      size_(std::exchange(other.size_, 0))
{
}

MappedImage& MappedImage::operator=(MappedImage&& other) noexcept
{
    if (this != &other)
    {
        unmap();
        base_ = std::exchange(other.base_, nullptr);
        guest_base_ = std::exchange(other.guest_base_, 0);
        size_ = std::exchange(other.size_, 0);
    }
    return *this;
}

void MappedImage::unmap() noexcept
{
    if (size_ != 0)
    {
        munmap(base_, size_);
    }
}

std::expected<MappedImage, ParseError> map_image(const std::vector<std::byte>& bytes)
{
    const auto image = inspect_bytes(bytes);
    if (!image)
    {
        return std::unexpected(image.error());
    }
    const auto reject = [&](std::string message)
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_mapping, image->slice_offset, std::move(message)});
    };
    if (image->file_type != "executable" && image->file_type != "dynamic library" &&
        image->file_type != "bundle")
    {
        return reject("only executable, dylib and bundle images can be mapped");
    }

    const long host_page_size = sysconf(_SC_PAGESIZE);
    if (host_page_size <= 0)
    {
        return std::unexpected(ParseError{ErrorCode::mapping_failed, image->slice_offset,
                                          "cannot query host page size"});
    }
    const auto page_size = static_cast<std::uint64_t>(host_page_size);
    std::uint64_t page_zero_end = 0;
    std::vector<Region> regions;
    for (const auto& segment : image->segments)
    {
        if (segment.name == "__PAGEZERO")
        {
            if (page_zero_end != 0 || segment.virtual_address != 0 || segment.virtual_size == 0 ||
                segment.virtual_size % page_size != 0 || segment.file_offset != 0 ||
                segment.file_size != 0 || segment.maximum_protection != 0 ||
                segment.initial_protection != 0 || segment.flags != 0)
            {
                return reject("invalid __PAGEZERO segment");
            }
            page_zero_end = segment.virtual_size;
            continue;
        }
        const auto maximum = segment.maximum_protection;
        const auto initial = segment.initial_protection;
        if (segment.file_size > segment.virtual_size || (maximum & ~vm_access) != 0 ||
            (initial & ~maximum) != 0)
        {
            return reject("invalid file size or protection in segment " + segment.name);
        }
        if (segment.virtual_size == 0)
        {
            continue;
        }
        if (segment.virtual_address % page_size != 0 ||
            (initial & (vm_write | vm_execute)) == (vm_write | vm_execute) ||
            (segment.flags & ~supported_flags) != 0)
        {
            return reject("unsupported alignment, protection or flags in segment " + segment.name);
        }
        const auto padding = (page_size - segment.virtual_size % page_size) % page_size;
        const auto available = std::numeric_limits<std::uint64_t>::max() - segment.virtual_address;
        if (segment.virtual_size > available || padding > available - segment.virtual_size)
        {
            return reject("virtual extent overflows in segment " + segment.name);
        }
        regions.push_back({&segment, segment.virtual_address + segment.virtual_size + padding});
    }
    if (regions.empty())
    {
        return reject("image has no mappable segments");
    }
    std::ranges::sort(regions, {},
                      [](const Region& region)
                      {
                          return region.segment->virtual_address;
                      });
    const auto guest_base = regions.front().segment->virtual_address;
    auto guest_end = page_zero_end;
    for (const auto& region : regions)
    {
        if (region.segment->virtual_address < guest_end)
        {
            return reject("overlapping virtual segment ranges");
        }
        guest_end = region.end;
    }
    if (guest_end - guest_base > max_image_span)
    {
        return reject("virtual image span exceeds the 512 MiB mapping limit");
    }

    const auto size = static_cast<std::size_t>(guest_end - guest_base);
    void* reservation = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reservation == MAP_FAILED)
    {
        return os_failure(image->slice_offset, "cannot reserve segment address space", errno);
    }
    MappedImage mapping(static_cast<std::byte*>(reservation), guest_base, size);
    for (const auto& region : regions)
    {
        const auto& segment = *region.segment;
        const auto file_offset = image->slice_offset + segment.file_offset;
        auto* destination = mapping.host_base() + (segment.virtual_address - guest_base);
        const auto length = static_cast<std::size_t>(region.end - segment.virtual_address);
        if (segment.file_size != 0)
        {
            if (mprotect(destination, length, PROT_READ | PROT_WRITE) != 0)
            {
                return os_failure(file_offset, "cannot make segment writable for copying", errno);
            }
            // Anonymous backing leaves the partial last file page and BSS zero-filled.
            std::memcpy(destination, bytes.data() + file_offset, segment.file_size);
        }
        if (mprotect(destination, length, native_protection(segment.initial_protection)) != 0)
        {
            return os_failure(file_offset, "cannot apply initial segment protections", errno);
        }
    }
    return mapping;
}

} // namespace logic_compat::macho
