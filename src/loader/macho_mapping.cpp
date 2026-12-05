// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/mapping.hpp>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iterator>
#include <limits>
#include <span>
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

struct Rebase
{
    std::uint64_t location;
    std::uint64_t target;
};

using Bytes = std::span<const std::byte>;

template <typename Integer> Integer read_little(Bytes bytes, std::size_t offset)
{
    std::uint64_t value = 0;
    for (std::size_t index = 0; index < sizeof(Integer); ++index)
    {
        value |= std::to_integer<std::uint64_t>(bytes[offset + index]) << (8 * index);
    }
    return static_cast<Integer>(value);
}

bool fits(std::uint64_t extent, std::uint64_t offset, std::uint64_t size)
{
    return offset <= extent && size <= extent - offset;
}

std::expected<std::vector<Rebase>, ParseError> decode_rebases(Bytes slice, const Inspection& image,
                                                              const std::vector<Region>& regions)
{
    constexpr std::uint64_t header_size = 28;
    constexpr std::uint64_t segment_header_size = 22;
    constexpr std::uint64_t max_rebases = 1'048'576;
    const auto error = [&](ErrorCode code, std::uint64_t offset, const char* message)
    {
        return std::unexpected(ParseError{code, image.slice_offset + offset, message});
    };
    if (!image.chained_fixups)
    {
        return error(ErrorCode::unsupported_fixups, 0, "image has no chained fixups");
    }
    const auto [payload_offset, payload_size] = *image.chained_fixups;
    const auto malformed = [&](std::uint64_t offset, const char* message)
    {
        return error(ErrorCode::malformed, payload_offset + offset, message);
    };
    const auto& base_segment = *regions.front().segment;
    const auto guest_base = base_segment.virtual_address;
    if (base_segment.name != "__TEXT" || base_segment.file_offset != 0 ||
        base_segment.file_size < 32)
    {
        return error(ErrorCode::unsupported_fixups, 0,
                     "chained fixups require __TEXT at image base");
    }
    const auto linkedit = std::ranges::find(image.segments, "__LINKEDIT", &Segment::name);
    if (linkedit == image.segments.end() || payload_offset < linkedit->file_offset ||
        !fits(linkedit->file_size, payload_offset - linkedit->file_offset, payload_size) ||
        payload_size < header_size)
    {
        return malformed(0, "chained fixups header or payload lies outside __LINKEDIT");
    }
    const auto payload = slice.subspan(payload_offset, payload_size);
    const auto version = read_little<std::uint32_t>(payload, 0);
    const auto starts_offset = read_little<std::uint32_t>(payload, 4);
    const auto imports_offset = read_little<std::uint32_t>(payload, 8);
    const auto symbols_offset = read_little<std::uint32_t>(payload, 12);
    const auto imports_count = read_little<std::uint32_t>(payload, 16);
    const auto imports_format = read_little<std::uint32_t>(payload, 20);
    const auto symbols_format = read_little<std::uint32_t>(payload, 24);
    if (version != 0 || imports_count != 0 || imports_format < 1 || imports_format > 3 ||
        symbols_format != 0)
    {
        return error(ErrorCode::unsupported_fixups, payload_offset,
                     "unsupported chained fixups header or image requires import binding");
    }
    if (starts_offset < header_size || imports_offset > symbols_offset ||
        symbols_offset > payload.size() || !fits(imports_offset, starts_offset, 4))
    {
        return malformed(4, "invalid chained starts, imports or symbols offsets");
    }
    const auto starts = payload.subspan(starts_offset, imports_offset - starts_offset);
    const auto segment_count = read_little<std::uint32_t>(starts, 0);
    const auto offset_table_end = 4 + std::uint64_t{segment_count} * 4;
    if (segment_count != image.segments.size() || offset_table_end > starts.size())
    {
        return malformed(starts_offset, "chained segment table does not match load commands");
    }

    std::vector<Rebase> rebases;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> records;
    for (std::size_t index = 0; index < segment_count; ++index)
    {
        const auto record_offset = read_little<std::uint32_t>(starts, 4 + index * 4);
        if (record_offset == 0)
        {
            continue;
        }
        const auto record_file_offset = std::uint64_t{starts_offset} + record_offset;
        if (record_offset < offset_table_end ||
            !fits(starts.size(), record_offset, segment_header_size))
        {
            return malformed(starts_offset + 4 + index * 4,
                             "invalid chained segment record offset");
        }
        const auto record = starts.subspan(record_offset);
        const auto record_size = read_little<std::uint32_t>(record, 0);
        const auto chain_page_size = read_little<std::uint16_t>(record, 4);
        const auto format = read_little<std::uint16_t>(record, 6);
        const auto segment_offset = read_little<std::uint64_t>(record, 8);
        const auto max_valid_pointer = read_little<std::uint32_t>(record, 16);
        const auto page_count = read_little<std::uint16_t>(record, 20);
        const auto& segment = image.segments[index];
        if (format != 2 && format != 6)
        {
            return error(ErrorCode::unsupported_fixups, payload_offset + record_file_offset + 6,
                         "unsupported chained pointer format");
        }
        if ((chain_page_size != 4096 && chain_page_size != 16384) || max_valid_pointer != 0 ||
            record_size != segment_header_size + std::uint64_t{page_count} * 2 ||
            record_size > record.size() || segment.virtual_address < guest_base ||
            segment.virtual_size == 0 || segment.name == "__PAGEZERO" ||
            segment_offset != segment.virtual_address - guest_base ||
            (page_count != 0 &&
             std::uint64_t{page_count - 1U} * chain_page_size >= segment.virtual_size))
        {
            return malformed(record_file_offset, "invalid chained segment layout");
        }
        records.emplace_back(record_offset, std::uint64_t{record_offset} + record_size);
        for (std::uint64_t page = 0; page < page_count; ++page)
        {
            const auto entry_offset = segment_header_size + page * 2;
            std::uint64_t location = read_little<std::uint16_t>(record, entry_offset);
            if (location == 0xffff)
            {
                continue;
            }
            if ((location & 0x8000) != 0)
            {
                return malformed(record_file_offset + entry_offset,
                                 "unexpected multiple chain starts");
            }
            const auto page_offset = page * chain_page_size;
            for (;;)
            {
                const auto segment_location = page_offset + location;
                if (!fits(chain_page_size, location, 8) ||
                    !fits(segment.file_size, segment_location, 8))
                {
                    return malformed(record_file_offset + entry_offset,
                                     "chain leaves file-backed page");
                }
                const auto file_location = segment.file_offset + segment_location;
                const auto raw = read_little<std::uint64_t>(slice, file_location);
                if ((raw >> 63) != 0 || (raw & (std::uint64_t{0xff} << 36)) != 0)
                {
                    return error(ErrorCode::unsupported_fixups, file_location,
                                 "chained bind or tagged pointer is unsupported");
                }
                if ((raw & (std::uint64_t{0x7f} << 44)) != 0)
                {
                    return error(ErrorCode::malformed, file_location,
                                 "nonzero reserved rebase bits");
                }
                auto target = raw & ((std::uint64_t{1} << 36) - 1);
                if (format == 2)
                {
                    if (target < guest_base)
                    {
                        return error(ErrorCode::malformed, file_location,
                                     "rebase target below image");
                    }
                    target -= guest_base;
                }
                const auto upper = std::ranges::upper_bound(
                    regions, target, {},
                    [&](const Region& region)
                    {
                        return region.segment->virtual_address - guest_base;
                    });
                if (upper == regions.begin() ||
                    target - (std::prev(upper)->segment->virtual_address - guest_base) >=
                        std::prev(upper)->segment->virtual_size)
                {
                    return error(ErrorCode::malformed, file_location,
                                 "rebase target outside segments");
                }
                if (rebases.size() == max_rebases)
                {
                    return error(ErrorCode::unsupported_fixups, file_location,
                                 "rebase count exceeds limit");
                }
                rebases.push_back({segment_offset + segment_location, target});
                const auto stride = ((raw >> 51) & 0xfff) * 4;
                if (stride == 0)
                {
                    break;
                }
                if (stride < 8)
                {
                    return error(ErrorCode::malformed, file_location,
                                 "overlapping chained pointers");
                }
                location += stride;
            }
        }
    }
    std::ranges::sort(records);
    for (std::size_t index = 1; index < records.size(); ++index)
    {
        if (records[index].first < records[index - 1].second)
        {
            return malformed(starts_offset + records[index].first,
                             "overlapping chained segment records");
        }
    }
    std::ranges::sort(rebases, {}, &Rebase::location);
    return rebases;
}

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
    return map_image(bytes, MappingMode::raw);
}

std::expected<MappedImage, ParseError> map_image(const std::vector<std::byte>& bytes,
                                                 MappingMode mode)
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

    std::vector<Rebase> rebases;
    if (mode == MappingMode::chained_rebases)
    {
        auto decoded = decode_rebases(Bytes(bytes).subspan(image->slice_offset, image->slice_size),
                                      *image, regions);
        if (!decoded)
        {
            return std::unexpected(std::move(decoded.error()));
        }
        rebases = std::move(*decoded);
    }

    const auto size = static_cast<std::size_t>(guest_end - guest_base);
    void* reservation = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reservation == MAP_FAILED)
    {
        return os_failure(image->slice_offset, "cannot reserve segment address space", errno);
    }
    MappedImage mapping(static_cast<std::byte*>(reservation), guest_base, size);
    auto rebase = rebases.begin();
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
            while (rebase != rebases.end() && rebase->location < region.end - guest_base)
            {
                const auto pointer =
                    reinterpret_cast<std::uintptr_t>(mapping.host_base() + rebase->target);
                std::memcpy(mapping.host_base() + rebase->location, &pointer, sizeof(pointer));
                ++rebase;
            }
        }
        if (mprotect(destination, length, native_protection(segment.initial_protection)) != 0)
        {
            return os_failure(file_offset, "cannot apply initial segment protections", errno);
        }
    }
    return mapping;
}

} // namespace logic_compat::macho
