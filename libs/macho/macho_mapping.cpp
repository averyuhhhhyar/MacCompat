// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/mapping.hpp>

#include <logic_compat/byte_range.hpp>
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/macho/binding.hpp>
#include <logic_compat/macho/fixups.hpp>
#include <logic_compat/macho/inspection_snapshot.hpp>

#include "macho_binding_internal.hpp"
#include "macho_dependencies_internal.hpp"
#include "macho_dyld_info_internal.hpp"
#include "macho_exports_internal.hpp"
#include "macho_image_queries_internal.hpp"
#include "macho_initializers_internal.hpp"
#include "macho_lazy_traps_internal.hpp"
#include "macho_objc_imports_internal.hpp"
#include "macho_tlv_internal.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iterator>
#include <limits>
#include <list>
#include <span>
#include <system_error>
#include <unordered_map>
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
constexpr std::size_t max_provider_trie_size = 16 * 1024 * 1024;
constexpr u64 max_graph_metadata_bytes = 128 * 1024 * 1024;
constexpr usize max_graph_reexport_probes = 1'048'576;
constexpr u32 mh_weak_defines = 0x8000;
constexpr i32 weak_lookup_ordinal = -3;
constexpr usize pending_weak_provider = std::numeric_limits<usize>::max();

struct Region
{
    const Segment* segment;
    std::uint64_t end;
};

struct ResolvedBind
{
    std::uint64_t location;
    std::uintptr_t value;
    usize provider_index;
};

using Bytes = std::span<const std::byte>;

template <std::unsigned_integral Integer>
auto read_little(Bytes bytes, usize offset) noexcept -> Integer
{
    return decode_integer<Integer>(bytes.subspan(offset).first<sizeof(Integer)>(),
                                   std::endian::little);
}

std::expected<std::vector<ChainedImport>, ParseError>
decode_imports(Bytes entries, Bytes symbols, std::uint32_t format, std::uint32_t count,
               std::size_t dependency_count, std::uint64_t file_offset)
{
    const std::size_t entry_size = format == 1 ? 4 : (format == 2 ? 8 : 16);
    if (count > entries.size() / entry_size)
    {
        return std::unexpected(
            ParseError{ErrorCode::malformed, file_offset, "chained import table overlaps symbols"});
    }
    constexpr std::size_t max_imports = 1'048'576;
    constexpr std::size_t max_name_bytes = 16 * 1024 * 1024;
    constexpr std::size_t max_symbol_length = 4096;
    if (count > max_imports)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_fixups, file_offset,
                                          "chained import count exceeds limit"});
    }
    std::vector<ChainedImport> imports;
    imports.reserve(count);
    std::size_t name_bytes = 0;
    for (std::size_t index = 0; index < count; ++index)
    {
        const auto entry_offset = index * entry_size;
        const auto malformed = [&](const char* message)
        {
            return std::unexpected(
                ParseError{ErrorCode::malformed, file_offset + entry_offset, message});
        };
        const bool wide = format == 3;
        const std::uint64_t record = wide ? read_little<std::uint64_t>(entries, entry_offset)
                                          : read_little<std::uint32_t>(entries, entry_offset);
        if (wide && ((record >> 17) & 0x7fff) != 0)
        {
            return malformed("nonzero reserved chained import bits");
        }
        const unsigned ordinal_bits = wide ? 16 : 8;
        const auto ordinal_limit = 1U << ordinal_bits;
        const auto encoded_ordinal = static_cast<unsigned>(record) & (ordinal_limit - 1);
        // dyld reserves the top 15 values for special ordinals. In the narrow
        // format, regular ordinals 128 through 240 are still positive.
        const auto ordinal =
            static_cast<std::int32_t>(encoded_ordinal) -
            (encoded_ordinal > ordinal_limit - 16 ? static_cast<std::int32_t>(ordinal_limit) : 0);
        const auto name_offset = record >> (wide ? 32 : 9);
        const bool weak = ((record >> ordinal_bits) & 1) != 0;
        if (ordinal < -3 || (ordinal > 0 && static_cast<std::size_t>(ordinal) > dependency_count))
        {
            return malformed("chained import library ordinal is outside dependency list");
        }
        if (name_offset >= symbols.size())
        {
            return malformed("chained import name offset exceeds symbol pool");
        }
        const auto tail = symbols.subspan(name_offset);
        const auto name = tail.first(std::min(tail.size(), max_symbol_length + 1));
        const auto terminator = std::ranges::find(name, std::byte{0});
        if (terminator == name.end())
        {
            return malformed("chained import name is unterminated or exceeds length limit");
        }
        const auto length = static_cast<std::size_t>(terminator - name.begin());
        if (length == 0)
        {
            return malformed("empty chained import name");
        }
        if (length > max_name_bytes - name_bytes)
        {
            return std::unexpected(ParseError{ErrorCode::unsupported_fixups,
                                              file_offset + entry_offset,
                                              "decoded chained import names exceed size limit"});
        }
        name_bytes += length;
        std::int64_t addend = 0;
        if (wide)
        {
            addend =
                static_cast<std::int64_t>(read_little<std::uint64_t>(entries, entry_offset + 8));
        }
        else if (format == 2)
        {
            addend =
                static_cast<std::int32_t>(read_little<std::uint32_t>(entries, entry_offset + 4));
        }
        imports.push_back({std::string(reinterpret_cast<const char*>(name.data()), length), ordinal,
                           weak, addend});
    }
    return imports;
}

std::expected<ChainedFixups, ParseError> decode_chained_fixups(Bytes slice, const Inspection& image,
                                                               bool rebases_only)
{
    constexpr std::uint64_t header_size = 28;
    constexpr std::uint64_t segment_header_size = 22;
    constexpr std::size_t max_fixups = 1'048'576;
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
    std::vector<const Segment*> segments;
    for (const auto& segment : image.segments)
    {
        if (segment.virtual_size != 0 && segment.name != "__PAGEZERO")
        {
            segments.push_back(&segment);
        }
    }
    std::ranges::sort(segments, {}, &Segment::virtual_address);
    if (segments.empty() || segments.front()->name != "__TEXT" ||
        segments.front()->file_offset != 0 || segments.front()->file_size < 32)
    {
        return error(ErrorCode::unsupported_fixups, 0,
                     "chained fixups require __TEXT at image base");
    }
    const auto guest_base = segments.front()->virtual_address;
    std::uint64_t previous_end = guest_base;
    for (const auto* segment : segments)
    {
        if (segment->virtual_address < previous_end ||
            add_overflows(segment->virtual_address, segment->virtual_size, previous_end))
        {
            return malformed(0, "chained fixups have overlapping or overflowing segment ranges");
        }
    }
    const auto linkedit = std::ranges::find(image.segments, "__LINKEDIT", &Segment::name);
    if (linkedit == image.segments.end() || payload_offset < linkedit->file_offset ||
        !byte_range_fits(linkedit->file_size, payload_offset - linkedit->file_offset,
                         payload_size) ||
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
    if (version != 0 || (rebases_only && imports_count != 0) || imports_format < 1 ||
        imports_format > 3 || symbols_format != 0)
    {
        return error(ErrorCode::unsupported_fixups, payload_offset,
                     "unsupported chained fixups header or image requires import binding");
    }
    if (starts_offset < header_size || imports_offset > symbols_offset ||
        symbols_offset > payload.size() || !byte_range_fits(imports_offset, starts_offset, 4))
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

    const auto dependency_count = std::ranges::count_if(image.dynamic_libraries,
                                                        [](const DynamicLibrary& library)
                                                        {
                                                            return library.kind != "id";
                                                        });
    auto imports =
        decode_imports(payload.subspan(imports_offset, symbols_offset - imports_offset),
                       payload.subspan(symbols_offset), imports_format, imports_count,
                       dependency_count, image.slice_offset + payload_offset + imports_offset);
    if (!imports)
    {
        return std::unexpected(std::move(imports.error()));
    }
    ChainedFixups fixups;
    fixups.imports = std::move(*imports);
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
            !byte_range_fits(starts.size(), record_offset, segment_header_size))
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
                if (!byte_range_fits(chain_page_size, location, 8) ||
                    !byte_range_fits(segment.file_size, segment_location, 8) ||
                    !byte_range_fits(segment.virtual_size, segment_location, 8))
                {
                    return malformed(record_file_offset + entry_offset,
                                     "chain leaves file-backed page");
                }
                const auto file_location = segment.file_offset + segment_location;
                const auto raw = read_little<std::uint64_t>(slice, file_location);
                if (fixups.rebases.size() + fixups.binds.size() == max_fixups)
                {
                    return error(ErrorCode::unsupported_fixups, file_location,
                                 "chained fixup count exceeds limit");
                }
                if ((raw >> 63) != 0)
                {
                    if (rebases_only)
                    {
                        return error(ErrorCode::unsupported_fixups, file_location,
                                     "chained bind requires import binding");
                    }
                    const auto import_index = static_cast<std::uint32_t>(raw & 0xffffff);
                    if (import_index >= fixups.imports.size() || ((raw >> 32) & 0x7ffff) != 0)
                    {
                        return error(ErrorCode::malformed, file_location,
                                     "invalid chained bind index or reserved bits");
                    }
                    fixups.binds.push_back({segment_offset + segment_location, import_index,
                                            static_cast<std::uint8_t>(raw >> 24)});
                }
                else
                {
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
                        segments, target, {},
                        [&](const Segment* target_segment)
                        {
                            return target_segment->virtual_address - guest_base;
                        });
                    if (upper == segments.begin() ||
                        target - ((*std::prev(upper))->virtual_address - guest_base) >=
                            (*std::prev(upper))->virtual_size)
                    {
                        return error(ErrorCode::malformed, file_location,
                                     "rebase target outside segments");
                    }
                    fixups.rebases.push_back({segment_offset + segment_location, target,
                                              static_cast<std::uint8_t>(raw >> 36)});
                }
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
    std::ranges::sort(fixups.rebases, {}, &ChainedRebase::location);
    std::ranges::sort(fixups.binds, {}, &ChainedBind::location);
    return fixups;
}

std::expected<ChainedFixups, ParseError> decode_fixups(Bytes slice, const Inspection& image,
                                                       bool rebases_only)
{
    if (!image.dyld_info)
    {
        return decode_chained_fixups(slice, image, rebases_only);
    }
    if (image.chained_fixups)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_fixups, image.slice_offset,
                                          "image has both chained and dyld-info fixups"});
    }
    auto fixups = detail::decode_dyld_info(slice, image);
    if (fixups && rebases_only && !fixups->binds.empty())
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_fixups, image.slice_offset,
                                          "image requires import binding"});
    }
    return fixups;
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

bool detail::has_chained_weak_lookups(std::span<const std::byte> slice, const Inspection& image)
{
    if (image.dyld_info || !image.chained_fixups)
    {
        return false;
    }
    const auto fixups = decode_chained_fixups(slice, image, false);
    return fixups && std::ranges::contains(fixups->imports, weak_lookup_ordinal,
                                           &ChainedImport::library_ordinal);
}

class detail::ImageStager
{
  public:
    static auto reserve(const Inspection& image, u64 span_limit, std::vector<Region>& regions)
        -> std::expected<MappedImage, ParseError>;
    static auto populate(MappedImage& mapping, Bytes slice, u64 slice_offset,
                         std::span<const Region> regions, std::span<const ChainedRebase> rebases,
                         std::span<const ResolvedBind> binds) -> std::expected<void, ParseError>;
    static std::expected<MappedImage, ParseError> stage(Bytes slice, const Inspection& image,
                                                        std::span<const ChainedRebase> rebases,
                                                        std::span<const ResolvedBind> binds,
                                                        std::uint64_t span_limit = max_image_span);
    static MappedImage host_placeholder() noexcept
    {
        return MappedImage(nullptr, 0, 0);
    }
};

std::expected<ChainedFixups, ParseError> inspect_chained_fixups(const std::vector<std::byte>& bytes)
{
    auto image = inspect_bytes(bytes);
    if (!image)
    {
        return std::unexpected(std::move(image.error()));
    }
    return decode_chained_fixups(Bytes(bytes).subspan(image->slice_offset, image->slice_size),
                                 *image, false);
}

std::expected<ChainedFixups, ParseError> inspect_fixups(const std::vector<std::byte>& bytes)
{
    auto image = inspect_bytes(bytes);
    if (!image)
    {
        return std::unexpected(std::move(image.error()));
    }
    return decode_fixups(Bytes(bytes).subspan(image->slice_offset, image->slice_size), *image,
                         false);
}

auto InspectionSnapshot::fixups() const -> std::expected<ChainedFixups, ParseError>
{
    return decode_fixups(source_->slice.view(), source_->inspection, false);
}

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
      size_(std::exchange(other.size_, 0)), tlv_storage_(std::move(other.tlv_storage_))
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
        tlv_storage_ = std::move(other.tlv_storage_);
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
    const auto slice = Bytes(bytes).subspan(image->slice_offset, image->slice_size);
    if (mode == MappingMode::chained_rebases)
    {
        auto decoded = decode_fixups(slice, *image, true);
        if (!decoded)
        {
            return std::unexpected(std::move(decoded.error()));
        }
        return detail::ImageStager::stage(slice, *image, decoded->rebases, {});
    }
    return detail::ImageStager::stage(slice, *image, {}, {});
}

std::expected<MappedImage, ParseError>
detail::ImageStager::stage(Bytes slice, const Inspection& image,
                           std::span<const ChainedRebase> rebases,
                           std::span<const ResolvedBind> binds, std::uint64_t span_limit)
{
    std::vector<Region> regions;
    auto mapping = reserve(image, span_limit, regions);
    if (!mapping)
    {
        return mapping;
    }
    auto status = populate(*mapping, slice, image.slice_offset, regions, rebases, binds);
    if (!status)
    {
        return std::unexpected(std::move(status.error()));
    }
    return mapping;
}

auto detail::ImageStager::reserve(const Inspection& image, u64 span_limit,
                                  std::vector<Region>& regions)
    -> std::expected<MappedImage, ParseError>
{
    const auto reject = [&](std::string message)
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_mapping, image.slice_offset, std::move(message)});
    };
    if (image.file_type != "executable" && image.file_type != "dynamic library" &&
        image.file_type != "bundle")
    {
        return reject("only executable, dylib and bundle images can be mapped");
    }

    const long host_page_size = sysconf(_SC_PAGESIZE);
    if (host_page_size <= 0)
    {
        return std::unexpected(ParseError{ErrorCode::mapping_failed, image.slice_offset,
                                          "cannot query host page size"});
    }
    const auto page_size = static_cast<std::uint64_t>(host_page_size);
    std::uint64_t page_zero_end = 0;
    for (const auto& segment : image.segments)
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
        u64 end;
        if (add_overflows(segment.virtual_address, segment.virtual_size, end) ||
            add_overflows(end, padding, end))
        {
            return reject("virtual extent overflows in segment " + segment.name);
        }
        regions.push_back({&segment, end});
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
    if (guest_end - guest_base > span_limit)
    {
        return reject("virtual image span exceeds the available mapping budget");
    }

    const auto size = static_cast<std::size_t>(guest_end - guest_base);
    void* reservation = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reservation == MAP_FAILED)
    {
        return os_failure(image.slice_offset, "cannot reserve segment address space", errno);
    }
    return MappedImage(static_cast<std::byte*>(reservation), guest_base, size);
}

auto detail::ImageStager::populate(MappedImage& mapping, Bytes slice, u64 slice_offset,
                                   std::span<const Region> regions,
                                   std::span<const ChainedRebase> rebases,
                                   std::span<const ResolvedBind> binds)
    -> std::expected<void, ParseError>
{
    const auto guest_base = mapping.guest_base();
    auto rebase = rebases.begin();
    auto bind = binds.begin();
    for (const auto& region : regions)
    {
        const auto& segment = *region.segment;
        const auto file_offset = slice_offset + segment.file_offset;
        auto* destination = mapping.host_base() + (segment.virtual_address - guest_base);
        const auto length = static_cast<std::size_t>(region.end - segment.virtual_address);
        if (segment.file_size != 0)
        {
            if (mprotect(destination, length, PROT_READ | PROT_WRITE) != 0)
            {
                return os_failure(file_offset, "cannot make segment writable for copying", errno);
            }
            // Anonymous backing leaves the partial last file page and BSS zero-filled.
            std::memcpy(destination, slice.data() + segment.file_offset, segment.file_size);
            while (rebase != rebases.end() && rebase->location < region.end - guest_base)
            {
                const auto address =
                    reinterpret_cast<std::uintptr_t>(mapping.host_base() + rebase->target);
                const auto pointer = address + (std::uint64_t{rebase->high8} << 56);
                std::memcpy(mapping.host_base() + rebase->location, &pointer, sizeof(pointer));
                ++rebase;
            }
            while (bind != binds.end() && bind->location < region.end - guest_base)
            {
                std::memcpy(mapping.host_base() + bind->location, &bind->value,
                            sizeof(bind->value));
                ++bind;
            }
        }
        if (mprotect(destination, length, native_protection(segment.initial_protection)) != 0)
        {
            return os_failure(file_offset, "cannot apply initial segment protections", errno);
        }
    }
    return {};
}

MappedProvider::MappedProvider(MappedImage mapping, Inspection inspection,
                               std::vector<std::byte> trie)
    : mapping_(std::move(mapping)), inspection_(std::move(inspection)), trie_(std::move(trie))
{
}

BoundImage::BoundImage(MappedImage provider, MappedImage consumer) noexcept
    : provider_(std::move(provider)), consumer_(std::move(consumer))
{
}

std::expected<MappedProvider, ParseError> map_provider(const std::vector<std::byte>& bytes)
{
    auto image = inspect_bytes(bytes);
    if (!image)
    {
        return std::unexpected(std::move(image.error()));
    }
    if (image->file_type != "dynamic library" || image->dynamic_libraries.size() != 1 ||
        image->dynamic_libraries.front().kind != "id" ||
        image->dynamic_libraries.front().path.empty() || !image->exports_trie ||
        image->exports_trie->size > max_provider_trie_size)
    {
        return std::unexpected(ParseError{
            ErrorCode::unsupported_binding, image->slice_offset,
            "provider needs an install name, no dependencies and a bounded export trie"});
    }
    const auto slice = Bytes(bytes).subspan(image->slice_offset, image->slice_size);
    const auto fixups = decode_fixups(slice, *image, true);
    if (!fixups)
    {
        return std::unexpected(fixups.error());
    }
    auto mapping = detail::ImageStager::stage(slice, *image, fixups->rebases, {});
    if (!mapping)
    {
        return std::unexpected(std::move(mapping.error()));
    }
    const auto trie = slice.subspan(image->exports_trie->file_offset, image->exports_trie->size);
    return MappedProvider(std::move(*mapping), std::move(*image),
                          std::vector<std::byte>(trie.begin(), trie.end()));
}

namespace
{

using HostSymbols = std::unordered_map<std::string_view, const HostSymbol*>;

struct TableRange
{
    u64 file_offset{};
    usize size{};
    usize cache_offset{};
    detail::SourceDigest digest{};
};

struct LegacyTables
{
    TableRange symbols;
    TableRange strings;

    auto storage_size() const -> usize
    {
        return std::max(symbols.cache_offset + symbols.size, strings.cache_offset + strings.size);
    }
};

auto fingerprint_tables(const detail::ImageSource& source)
    -> std::expected<LegacyTables, ParseError>
{
    const auto& table = source.symbols;
    const usize symbol_size = usize{table.symbol_count} * 16;
    LegacyTables tables{{table.symbol_offset, symbol_size},
                        {table.string_offset, table.string_size}};
    // Pack disjoint ranges without the gap; preserve any overlap in the original slice.
    auto* first = &tables.symbols;
    auto* second = &tables.strings;
    if (first->file_offset > second->file_offset)
    {
        std::swap(first, second);
    }
    second->cache_offset = std::min<u64>(first->size, second->file_offset - first->file_offset);
    for (auto* range : {first, second})
    {
        const auto bytes = source.slice.view().subspan(range->file_offset, range->size);
        range->file_offset += source.inspection.slice_offset;
        auto digest = detail::fingerprint_range(bytes, range->file_offset);
        if (!digest)
        {
            return std::unexpected(std::move(digest.error()));
        }
        range->digest = *digest;
    }
    return tables;
}

struct ProviderView
{
    const MappedImage& mapping;
    const Inspection& inspection;
    Bytes trie;
    std::size_t dependency_count;
    const HostSymbols* host = nullptr;
    const HostImage* host_image = nullptr;
    LegacyTables tables{};
};

struct BindProvider
{
    std::vector<usize> search_order;
    usize last_use = 0;
    std::optional<ProviderView> view;
    usize first_use = std::numeric_limits<usize>::max();
};

struct StagingStep
{
    usize index;
    usize stage;
    bool reserve_only;
};

auto staging_steps(std::span<const usize> order, std::span<const BindProvider> providers)
    -> std::vector<StagingStep>
{
    std::vector<StagingStep> steps;
    for (usize stage = 0; stage < order.size(); ++stage)
    {
        const auto index = order[stage];
        const auto first = providers[index].first_use;
        if (first <= stage)
        {
            steps.push_back({index, first, true});
        }
        steps.push_back({index, stage, false});
    }
    // Publish export addresses before a cycle's first bind. Populate from verified
    // rereads in DFS completion order without keeping all the cycle's slices alive.
    std::ranges::sort(steps, {},
                      [](const StagingStep& step)
                      {
                          return std::pair{step.stage, !step.reserve_only};
                      });
    return steps;
}

auto plan_providers(const DependencyGraph& graph, std::span<const usize> staging_order)
    -> std::vector<BindProvider>
{
    std::vector<BindProvider> providers(graph.images.size());
    for (usize stage = 0; stage < staging_order.size(); ++stage)
    {
        const auto index = staging_order[stage];
        auto& provider = providers[index];
        provider.last_use = stage;
        provider.search_order.push_back(index);
        std::vector<bool> seen(providers.size());
        seen[index] = true;
        for (const auto& edge : graph.images[index].dependencies)
        {
            if (edge.reexport && edge.image_index)
            {
                for (const auto candidate : providers[*edge.image_index].search_order)
                {
                    if (!seen[candidate])
                    {
                        seen[candidate] = true;
                        provider.search_order.push_back(candidate);
                    }
                }
            }
        }
    }
    // An umbrella's consumers also use its reexports, even across a load back to the umbrella.
    for (usize stage = 0; stage < staging_order.size(); ++stage)
    {
        const auto index = staging_order[stage];
        for (const auto& edge : graph.images[index].dependencies)
        {
            if (edge.image_index)
            {
                for (const auto candidate : providers[*edge.image_index].search_order)
                {
                    auto& provider = providers[candidate];
                    provider.first_use = std::min(provider.first_use, stage);
                    provider.last_use = std::max(provider.last_use, stage);
                }
            }
        }
    }
    return providers;
}

const Segment* export_segment(const MappedImage& mapping, const Inspection& image,
                              std::uint64_t value)
{
    const auto base = mapping.guest_base();
    const auto segment = std::ranges::find_if(
        image.segments,
        [&](const Segment& candidate)
        {
            if (candidate.virtual_address < base || candidate.initial_protection == 0)
            {
                return false;
            }
            const auto begin = candidate.virtual_address - base;
            return value >= begin && value - begin < candidate.virtual_size;
        });
    return segment == image.segments.end() ? nullptr : &*segment;
}

struct BindTarget
{
    const std::byte* host_base;
    u64 offset;
    u64 begin;
    u64 end;
    usize provider_index;
};

class LegacyLookup
{
    struct Entry
    {
        usize index;
        detail::SourceBytes bytes;
    };
    const DependencyGraph& graph_;
    const detail::SourceAuthorities& authorities_;
    std::list<Entry> entries_;
    std::vector<std::list<Entry>::iterator> by_image_;
    u64 cached_bytes_ = 0;
    u64 budget_ = 0;
    u64 remaining_reads_;

    void trim(u64 limit)
    {
        while (cached_bytes_ > limit)
        {
            release(entries_.back().index);
        }
    }

  public:
    LegacyLookup(const DependencyGraph& graph, const detail::SourceAuthorities& authorities,
                 u64 reread_budget)
        : graph_(graph), authorities_(authorities), by_image_(graph.images.size(), entries_.end()),
          remaining_reads_(reread_budget)
    {
    }

    void set_budget(u64 budget)
    {
        budget_ = budget;
        trim(budget);
    }

    void release(usize index)
    {
        auto& cached = by_image_[index];
        if (cached != entries_.end())
        {
            cached_bytes_ -= cached->bytes.size();
            entries_.erase(cached);
            cached = entries_.end();
        }
    }

    auto probe(usize index, const LegacyTables& tables, const std::string& name,
               u64 consumer_offset, usize& remaining_probes)
        -> std::expected<std::optional<Export>, ParseError>;

  private:
    auto get(usize index, const LegacyTables& tables) -> std::expected<Bytes, ParseError>
    {
        auto& cached = by_image_[index];
        if (cached != entries_.end())
        {
            entries_.splice(entries_.begin(), entries_, cached);
            return cached->bytes.view();
        }
        const auto& path = graph_.images[index].path;
        const auto size = tables.storage_size();
        if (size > budget_ || size > remaining_reads_)
        {
            return std::unexpected(
                ParseError{ErrorCode::dependency_limit, tables.symbols.file_offset,
                           size > budget_ ? "legacy tables exceed live source limit"
                                          : "legacy export reread limit exceeded"});
        }
        trim(budget_ - size);
        remaining_reads_ -= size;
        auto file = authorities_.open(path);
        if (!file)
        {
            return std::unexpected(std::move(file.error()));
        }
        detail::SourceBytes bytes(size);
        std::array ranges{&tables.symbols, &tables.strings};
        std::ranges::sort(ranges, {}, &TableRange::file_offset);
        usize filled = 0;
        for (const auto* range : ranges)
        {
            const auto prefix = std::min(range->size, filled - range->cache_offset);
            auto result = detail::read_verified_range(
                *file, range->file_offset,
                bytes.writable().subspan(range->cache_offset, range->size), range->digest, prefix);
            if (!result)
            {
                return std::unexpected(std::move(result.error()));
            }
            filled += range->size - prefix;
        }
        cached = entries_.emplace(entries_.begin(), index, std::move(bytes));
        cached_bytes_ += cached->bytes.size();
        return cached->bytes.view();
    }
};

struct RetainedExportTrie
{
    detail::SourceBytes storage;
    LinkEditData trie{};

    [[nodiscard]] auto view() const -> Bytes
    {
        return storage.view().subspan(trie.file_offset, trie.size);
    }

    void retain(detail::ImageSource& source, u64& remaining_source, LegacyLookup& legacy)
    {
        const auto source_trie = source.inspection.exports_trie.value_or(LinkEditData{});
        if (source_trie.size == 0 || source_trie.size > max_provider_trie_size)
        {
            return;
        }

        trie = source_trie;
        const auto spare = remaining_source - source.slice.size();
        if (trie.size <= spare)
        {
            legacy.set_budget(spare - trie.size);
            const auto bytes = source.slice.view().subspan(trie.file_offset, trie.size);
            storage = detail::SourceBytes(trie.size);
            std::ranges::copy(bytes, storage.writable().begin());
            trie.file_offset = 0;
        }
        else
        {
            // Keep the validated source as backing when copying would exceed the live budget.
            storage = std::move(source.slice);
        }
        remaining_source -= storage.size();
    }
};

auto LegacyLookup::probe(usize provider, const LegacyTables& tables, const std::string& name,
                         u64 consumer_offset, usize& remaining_probes)
    -> std::expected<std::optional<Export>, ParseError>
{
    if (tables.symbols.size == 0)
    {
        return std::nullopt;
    }
    auto bytes = get(provider, tables);
    if (!bytes)
    {
        auto error = std::move(bytes.error());
        error.message = graph_.images[provider].path.string() + ": " + error.message;
        return std::unexpected(std::move(error));
    }
    const auto symbols = bytes->subspan(tables.symbols.cache_offset, tables.symbols.size);
    const auto strings = bytes->subspan(tables.strings.cache_offset, tables.strings.size);
    constexpr u8 external_absolute = 0x03, external_section = 0x0f, external_indirect = 0x0b;
    constexpr usize record_size = 16;
    const auto limit = [&]
    {
        return std::unexpected(ParseError{ErrorCode::dependency_limit, consumer_offset,
                                          "graph re-export lookup limit exceeded probing " +
                                              graph_.images[provider].path.string()});
    };
    const auto name_bytes = name.size() + 1;
    for (auto entries = symbols; !entries.empty(); entries = entries.subspan(record_size))
    {
        if (remaining_probes == 0)
        {
            return limit();
        }
        --remaining_probes;
        const auto type = std::to_integer<u8>(entries[4]);
        if (type != external_absolute && type != external_section && type != external_indirect)
        {
            continue;
        }
        const auto index = read_little<u32>(entries, 0);
        if (index == 0 || !byte_range_fits(strings.size(), index, name_bytes))
        {
            continue;
        }
        // Charge name comparisons in nlist-sized units, including the terminating NUL.
        const auto cost = (name_bytes + record_size - 1) / record_size;
        if (cost > remaining_probes)
        {
            return limit();
        }
        remaining_probes -= cost;
        if (std::memcmp(strings.data() + index, name.c_str(), name_bytes) == 0)
        {
            return std::unexpected(ParseError{ErrorCode::unsupported_binding, consumer_offset,
                                              "cannot bind from legacy symbol table for " + name +
                                                  " in " + graph_.images[provider].path.string()});
        }
    }
    return std::nullopt;
}

auto guest_export(const BindProvider& candidate, const std::string& name, u64 consumer_offset,
                  LegacyLookup* legacy, usize& remaining_probes)
    -> std::expected<std::optional<Export>, ParseError>
{
    const auto& provider = *candidate.view;
    const auto& trie = provider.inspection.exports_trie;
    if (legacy && (!trie || trie->size == 0))
    {
        return legacy->probe(candidate.search_order.front(), provider.tables, name, consumer_offset,
                             remaining_probes);
    }
    if (!trie || trie->size > max_provider_trie_size)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_binding, consumer_offset,
                                          "provider needs a bounded export trie for " + name});
    }
    const auto file_offset = provider.inspection.slice_offset + trie->file_offset;
    return detail::lookup_export_in_trie(provider.trie, name, provider.dependency_count,
                                         file_offset);
}

auto export_target(const BindProvider& candidate, const Export& symbol, const std::string& name,
                   u64 consumer_offset) -> std::expected<BindTarget, ParseError>
{
    const auto& provider = *candidate.view;
    if (symbol.kind != ExportKind::regular || symbol.resolver_offset)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_binding, consumer_offset,
                                          "unsupported export kind for " + name});
    }
    const auto* segment = export_segment(provider.mapping, provider.inspection, symbol.value);
    if (!segment)
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_binding, consumer_offset,
                       "export is outside accessible provider segments: " + name});
    }
    const auto begin = segment->virtual_address - provider.mapping.guest_base();
    return BindTarget{provider.mapping.host_base(), symbol.value, begin,
                      begin + segment->virtual_size, candidate.search_order.front()};
}

auto direct_target(const BindProvider& candidate, const std::string& name, u64 consumer_offset,
                   LegacyLookup* legacy, usize& remaining_reexport_probes)
    -> std::expected<std::optional<BindTarget>, ParseError>
{
    const auto index = candidate.search_order.front();
    const auto& provider = *candidate.view;
    if (provider.host)
    {
        const auto& image = *provider.host_image;
        if (image.deferred)
        {
            return std::unexpected(ParseError{ErrorCode::unresolved_symbol, consumer_offset,
                                              "cannot defer " + std::string(image.install_name) +
                                                  ": imports " + name});
        }
        const auto symbol = provider.host->find(name);
        if (symbol != provider.host->end())
        {
            const auto* address = reinterpret_cast<const std::byte*>(symbol->second->address);
            return BindTarget{address, 0, 0, std::max<u64>(symbol->second->size, 1), index};
        }
        if (const auto resolved = image.resolve ? image.resolve(name, image.context) : 0)
        {
            return BindTarget{reinterpret_cast<const std::byte*>(resolved), 0, 0, 1, index};
        }
        return std::nullopt;
    }
    auto symbol = guest_export(candidate, name, consumer_offset, legacy, remaining_reexport_probes);
    if (!symbol)
    {
        return std::unexpected(std::move(symbol.error()));
    }
    if (!*symbol)
    {
        return std::nullopt;
    }
    return export_target(candidate, **symbol, name, consumer_offset);
}

auto bound_pointer(const BindTarget& target, i64 addend, u8 inline_addend, const std::string& name,
                   u64 consumer_offset) -> std::expected<uptr, ParseError>
{
    // Mapping spans are bounded, so the offsets and differences fit in int64_t.
    const auto offset = static_cast<i64>(target.offset + inline_addend);
    if (addend < static_cast<i64>(target.begin) - offset ||
        addend >= static_cast<i64>(target.end) - offset)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_binding, consumer_offset,
                                          "bind addend leaves provider segment: " + name});
    }
    return reinterpret_cast<uptr>(target.host_base + (offset + addend));
}

struct WeakImport
{
    std::string name;
    i64 addend;
    std::optional<BindTarget> winner;
    // A chained weak-lookup import flagged weak-import binds to null when nothing defines it.
    bool optional = false;
};

struct WeakUses
{
    std::vector<WeakImport> imports;
    std::vector<ChainedBind> slots;
};

// Classic weak-bind uses always wait for the graph. An explicit weak-lookup ordinal does so
// only in a chained image; dyld resolves both through the same search of the loaded images.
auto binds_through_graph(const ChainedImport& import, bool chained) -> bool
{
    return import.coalesced || (chained && import.library_ordinal == weak_lookup_ordinal);
}

// Keep just the names and locations with actual writes, not the active image or its opcode tables.
// dyld resolves every chained import, so a chained weak lookup is kept even without a slot.
auto collect_weak_uses(const ChainedFixups& fixups, bool chained, u64& budget, u64 file_offset)
    -> std::expected<WeakUses, ParseError>
{
    WeakUses result;
    const auto weak_slot = [&](const ChainedBind& bind)
    {
        return binds_through_graph(fixups.imports[bind.import_index], chained);
    };
    const auto limit = [&]
    {
        return std::unexpected(ParseError{ErrorCode::dependency_limit, file_offset,
                                          "graph weak binds exceed metadata limit"});
    };
    const auto unseen = static_cast<u32>(fixups.imports.size());
    std::vector<u32> indices(fixups.imports.size(), unseen);
    usize import_count = 0;
    usize count = 0;
    if (chained)
    {
        for (usize i = 0; i < indices.size(); ++i)
        {
            if (fixups.imports[i].library_ordinal == weak_lookup_ordinal)
            {
                indices[i] = 0;
                ++import_count;
            }
        }
    }
    for (const auto& slot : fixups.binds)
    {
        if (!weak_slot(slot))
        {
            continue;
        }
        ++count;
        if (indices[slot.import_index] == unseen)
        {
            indices[slot.import_index] = 0;
            ++import_count;
        }
    }
    if (count * sizeof(ChainedBind) + import_count * sizeof(WeakImport) > budget)
    {
        return limit();
    }
    result.slots.reserve(count);
    result.imports.reserve(import_count);
    const auto storage = result.slots.capacity() * sizeof(ChainedBind) +
                         result.imports.capacity() * sizeof(WeakImport);
    if (storage > budget)
    {
        return limit();
    }
    budget -= storage;
    for (usize i = 0; i < indices.size(); ++i)
    {
        if (indices[i] != unseen)
        {
            const auto& import = fixups.imports[i];
            indices[i] = static_cast<u32>(result.imports.size());
            auto& saved = result.imports.emplace_back(import.symbol, import.addend, std::nullopt,
                                                      !import.coalesced && import.weak_import);
            const auto bytes = saved.name.capacity() + 1;
            if (bytes > budget)
            {
                return limit();
            }
            budget -= bytes;
        }
    }
    for (const auto& slot : fixups.binds)
    {
        if (weak_slot(slot))
        {
            result.slots.push_back({slot.location, indices[slot.import_index], slot.inline_addend});
        }
    }
    return result;
}

auto dependency_search_order(const DependencyGraph& graph, usize root_image) -> std::vector<usize>
{
    std::vector<usize> order{root_image};
    std::vector<bool> registered(graph.images.size()), expanded(graph.images.size());
    registered[root_image] = true;
    const auto expand = [&](auto& self, usize index) -> void
    {
        if (expanded[index])
        {
            return;
        }
        expanded[index] = true;
        // dyld loads all direct dependencies before asking each to load its children.
        const auto& edges = graph.images[index].dependencies;
        for (const auto& edge : edges)
        {
            if (edge.image_index && !registered[*edge.image_index])
            {
                registered[*edge.image_index] = true;
                order.push_back(*edge.image_index);
            }
        }
        for (const auto& edge : edges)
        {
            if (edge.image_index)
            {
                self(self, *edge.image_index);
            }
        }
    };
    expand(expand, root_image);
    return order;
}

auto weak_provider_order(const DependencyGraph& graph, std::span<const Inspection> inspections)
    -> std::vector<usize>
{
    auto order = dependency_search_order(graph, 0);
    std::erase_if(order,
                  [&](usize index)
                  {
                      return (inspections[index].flags & mh_weak_defines) == 0;
                  });
    return order;
}

auto apply_weak_uses(WeakUses& uses, const MappedImage& mapping, std::span<const usize> order,
                     std::span<const BindProvider> providers, u64 file_offset, LegacyLookup& legacy,
                     usize& probes) -> std::expected<void, ParseError>
{
    for (auto& import : uses.imports)
    {
        std::optional<Export> winner;
        usize provider = 0;
        for (const auto index : order)
        {
            if (!probes)
            {
                return std::unexpected(ParseError{ErrorCode::dependency_limit, file_offset,
                                                  "graph weak lookup limit exceeded"});
            }
            --probes;
            auto symbol = guest_export(providers[index], import.name, file_offset, &legacy, probes);
            if (!symbol)
            {
                return std::unexpected(std::move(symbol.error()));
            }
            if (*symbol && (!winner || !(**symbol).weak_definition))
            {
                winner = std::move(*symbol);
                provider = index;
                if (!winner->weak_definition)
                {
                    break;
                }
            }
        }
        if (!winner)
        {
            if (import.optional)
            {
                continue;
            }
            return std::unexpected(ParseError{ErrorCode::unresolved_symbol, file_offset,
                                              "missing coalesced definition " + import.name});
        }
        auto target = export_target(providers[provider], *winner, import.name, file_offset);
        if (!target)
        {
            return std::unexpected(std::move(target.error()));
        }
        import.winner = *target;
    }
    for (const auto& slot : uses.slots)
    {
        const auto& import = uses.imports[slot.import_index];
        if (!import.winner)
        {
            if (import.addend != 0 || slot.inline_addend != 0)
            {
                return std::unexpected(
                    ParseError{ErrorCode::unsupported_binding, file_offset,
                               "missing weak import has an addend: " + import.name});
            }
            // Staging already wrote the null pointer.
            continue;
        }
        auto value = bound_pointer(*import.winner, import.addend, slot.inline_addend, import.name,
                                   file_offset);
        if (!value)
        {
            return std::unexpected(std::move(value.error()));
        }
        // Classic pointer destinations were validated as file-backed, writable and non-executable;
        // the graph checks chained ones when it stages their image.
        std::memcpy(mapping.host_base() + slot.location, &*value, sizeof(*value));
    }
    return {};
}

// Where a graph image's unresolved lazy imports go instead of failing its bind.
struct LazyFallback
{
    detail::MissingLazyTraps& traps;
    const DependencyGraph& graph;
    usize importer;
    u64& metadata_budget;
};

// An import can wait for its first call only if every slot bound to it is a lazy pointer.
auto lazy_only_imports(const ChainedFixups& fixups) -> std::vector<bool>
{
    std::vector<bool> lazy(fixups.imports.size());
    std::vector<bool> strict(fixups.imports.size());
    for (const auto& bind : fixups.binds)
    {
        const bool deferrable = bind.lazy && bind.inline_addend == 0;
        (deferrable ? lazy : strict)[bind.import_index] = true;
    }
    for (usize index = 0; index < lazy.size(); ++index)
    {
        lazy[index] = lazy[index] && !strict[index] && fixups.imports[index].addend == 0;
    }
    return lazy;
}

std::expected<std::vector<ResolvedBind>, ParseError>
resolve_binds(const ChainedFixups& fixups, std::span<const std::optional<usize>> ordinals,
              std::span<const BindProvider> providers, u64 consumer_offset,
              usize& remaining_reexport_probes, LegacyLookup* legacy = nullptr,
              const LazyFallback* fallback = nullptr, bool chained_weak_lookups = false)
{
    const auto failure = [&](ErrorCode code, std::string message)
    {
        return std::unexpected(ParseError{code, consumer_offset, std::move(message)});
    };
    const auto unsupported = [&](std::string message)
    {
        return failure(ErrorCode::unsupported_binding, std::move(message));
    };
    const auto lazy_only = fallback ? lazy_only_imports(fixups) : std::vector<bool>{};
    std::vector<std::optional<BindTarget>> targets;
    targets.reserve(fixups.imports.size());
    for (const auto& import : fixups.imports)
    {
        if (binds_through_graph(import, chained_weak_lookups))
        {
            targets.push_back(std::nullopt);
            continue;
        }
        if (import.library_ordinal <= 0 ||
            static_cast<std::size_t>(import.library_ordinal) > ordinals.size())
        {
            return unsupported("unsupported library ordinal for " + import.symbol);
        }
        const auto& index = ordinals[import.library_ordinal - 1];
        if (!index)
        {
            if (!import.weak_import)
            {
                return failure(ErrorCode::unresolved_symbol, "missing strong import " +
                                                                 import.symbol +
                                                                 " from absent weak library");
            }
            targets.push_back(std::nullopt);
            continue;
        }
        const auto& provider = providers[*index];
        std::optional<BindTarget> target;
        for (const auto candidate : provider.search_order)
        {
            if (candidate != *index)
            {
                if (remaining_reexport_probes == 0)
                {
                    return failure(ErrorCode::dependency_limit,
                                   "graph re-export lookup limit exceeded");
                }
                --remaining_reexport_probes;
            }
            auto found = direct_target(providers[candidate], import.symbol, consumer_offset,
                                       provider.search_order.size() > 1 ? legacy : nullptr,
                                       remaining_reexport_probes);
            if (!found)
            {
                return std::unexpected(std::move(found.error()));
            }
            if (*found)
            {
                target = *found;
                break;
            }
        }
        if (!target && !import.weak_import)
        {
            if (!fallback || !lazy_only[targets.size()])
            {
                auto message = "missing strong import " + import.symbol;
                if (const auto* host = provider.view->host_image)
                {
                    message += " from host image " + std::string(host->install_name);
                }
                return failure(ErrorCode::unresolved_symbol, std::move(message));
            }
            const auto& images = fallback->graph.images;
            auto entry =
                fallback->traps.add({import.symbol, images[fallback->importer].path.string(),
                                     images[*index].path.string()},
                                    fallback->metadata_budget);
            if (!entry)
            {
                return failure(entry.error().code, std::move(entry.error().message));
            }
            target = BindTarget{reinterpret_cast<const std::byte*>(*entry), 0, 0, 1, *index};
        }
        targets.push_back(target);
    }

    std::vector<ResolvedBind> binds;
    binds.reserve(fixups.binds.size());
    for (const auto& bind : fixups.binds)
    {
        const auto& target = targets[bind.import_index];
        const auto& import = fixups.imports[bind.import_index];
        if (binds_through_graph(import, chained_weak_lookups))
        {
            // The graph will fill this writable slot once the executable is mapped.
            binds.push_back({bind.location, 0, pending_weak_provider});
            continue;
        }
        if (!target)
        {
            if (import.addend != 0 || bind.inline_addend != 0)
            {
                return unsupported("missing weak import has an addend: " + import.symbol);
            }
            binds.push_back({bind.location, 0, 0});
            continue;
        }
        auto address = bound_pointer(*target, import.addend, bind.inline_addend, import.symbol,
                                     consumer_offset);
        if (!address)
        {
            return std::unexpected(std::move(address.error()));
        }
        binds.push_back({bind.location, *address, target->provider_index});
    }
    return binds;
}

} // namespace

std::expected<BoundImage, ParseError> bind_image(const std::vector<std::byte>& bytes,
                                                 MappedProvider&& provider)
{
    auto image = inspect_bytes(bytes);
    if (!image)
    {
        return std::unexpected(std::move(image.error()));
    }
    const auto unsupported = [&](const char* message)
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_binding, image->slice_offset, message});
    };
    if (provider.mapping_.size() == 0)
    {
        return unsupported("provider has no mapping");
    }
    const auto& dependency_name = provider.inspection_.dynamic_libraries.front().path;
    const DynamicLibrary* dependency = nullptr;
    for (const auto& library : image->dynamic_libraries)
    {
        if (library.kind == "id")
        {
            continue;
        }
        if (dependency || (library.kind != "load" && library.kind != "weak load"))
        {
            return unsupported("consumer needs exactly one regular or weak dependency");
        }
        dependency = &library;
    }
    if (image->file_type != "dynamic library" || !dependency || dependency->path != dependency_name)
    {
        return unsupported("consumer dependency does not match provider install name");
    }
    const auto slice = Bytes(bytes).subspan(image->slice_offset, image->slice_size);
    auto fixups = decode_fixups(slice, *image, false);
    if (!fixups)
    {
        return std::unexpected(std::move(fixups.error()));
    }
    if (std::ranges::any_of(fixups->binds,
                            [&](const ChainedBind& slot)
                            {
                                return fixups->imports[slot.import_index].coalesced;
                            }))
    {
        return unsupported("classic weak binds require graph-wide binding");
    }
    const BindProvider direct{
        {0}, 0, ProviderView{provider.mapping_, provider.inspection_, provider.trie_, 0}};
    const std::optional<usize> ordinal{0};
    usize remaining_reexport_probes = 0;
    auto binds = resolve_binds(*fixups, std::span(&ordinal, 1), std::span(&direct, 1),
                               image->slice_offset, remaining_reexport_probes);
    if (!binds)
    {
        return std::unexpected(std::move(binds.error()));
    }
    auto consumer = detail::ImageStager::stage(slice, *image, fixups->rebases, *binds);
    if (!consumer)
    {
        return std::unexpected(std::move(consumer.error()));
    }
    return BoundImage(std::move(provider.mapping_), std::move(*consumer));
}

namespace
{

// Charge reserved record storage and owned strings; inline strings are conservatively
// counted again. The graph reader does not collect individual symbol records.
u64 inspection_storage(const Inspection& image)
{
    const auto records = [](const auto& items)
    {
        return items.capacity() * sizeof(items.front());
    };
    u64 bytes = sizeof(image) + image.container_kind.capacity() + image.file_type.capacity() +
                image.architecture.name.capacity() + records(image.slices) +
                records(image.unknown_required_commands) + records(image.segments) +
                records(image.dynamic_libraries) + records(image.build_versions) +
                records(image.run_paths);
    if (image.dynamic_linker)
    {
        bytes += image.dynamic_linker->capacity();
    }
    for (const auto& slice : image.slices)
    {
        bytes += slice.architecture.name.capacity();
    }
    for (const auto& segment : image.segments)
    {
        bytes += segment.name.capacity() + records(segment.sections);
        for (const auto& section : segment.sections)
        {
            bytes += section.name.capacity() + section.segment_name.capacity();
        }
    }
    for (const auto& library : image.dynamic_libraries)
    {
        bytes += library.path.capacity() + library.kind.capacity();
    }
    for (const auto& path : image.run_paths)
    {
        bytes += path.capacity();
    }
    return bytes;
}

MainEntryPlan plan_main_entry(const Inspection& image, const MappedImage& mapping)
{
    if (image.file_type != "executable")
    {
        return std::nullopt;
    }
    if (!image.has_main_entry_point || image.has_thread_entry)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_entry_point, image.slice_offset,
                                          "executable needs LC_MAIN without LC_UNIXTHREAD"});
    }
    constexpr std::uint32_t instruction_flags = 0x80000400; // PURE_INSTRUCTIONS | SOME_INSTRUCTIONS
    const auto offset = image.main_entry_point;
    const auto guest_base = mapping.guest_base();
    if (offset != 0 && offset < mapping.size())
    {
        for (const auto& segment : image.segments)
        {
            if ((segment.initial_protection & vm_execute) == 0 ||
                segment.virtual_address < guest_base)
            {
                continue;
            }
            const auto begin = segment.virtual_address - guest_base;
            if (offset < begin || !byte_range_fits(segment.file_size, offset - begin, 1))
            {
                continue;
            }
            for (const auto& section : segment.sections)
            {
                if (!section.has_file_contents || (section.flags & instruction_flags) == 0 ||
                    section.segment_name != segment.name ||
                    section.address < segment.virtual_address)
                {
                    continue;
                }
                const auto section_offset = section.address - segment.virtual_address;
                if (byte_range_fits(segment.file_size, section_offset, section.size) &&
                    section.file_offset == segment.file_offset + section_offset &&
                    offset - begin >= section_offset &&
                    byte_range_fits(section.size, offset - begin - section_offset, 1))
                {
                    return MainEntry{offset, image.main_stack_size};
                }
            }
        }
    }
    return std::unexpected(ParseError{ErrorCode::malformed, image.slice_offset,
                                      "LC_MAIN target is outside file-backed executable code"});
}

std::expected<std::optional<Export>, ParseError> mapped_export(const MappedImage& mapping,
                                                               const Inspection& image,
                                                               std::size_t dependency_count,
                                                               std::string_view name)
{
    const auto failure = [&](std::string_view reason)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_binding, 0,
                                          std::string(name) + ": " + std::string(reason)});
    };
    if (!image.exports_trie)
    {
        return failure("missing readable export trie");
    }
    const auto [offset, size] = *image.exports_trie;
    const auto file_offset = image.slice_offset + offset;
    if (size == 0)
    {
        return detail::lookup_export_in_trie({}, name, dependency_count, file_offset);
    }
    const auto linkedit = std::ranges::find(image.segments, "__LINKEDIT", &Segment::name);
    if (linkedit == image.segments.end() || !(linkedit->initial_protection & vm_read) ||
        linkedit->virtual_address < mapping.guest_base())
    {
        return failure("missing readable export trie");
    }
    if (size > max_provider_trie_size || offset < linkedit->file_offset ||
        !byte_range_fits(linkedit->file_size, offset - linkedit->file_offset, size))
    {
        return failure("export trie is outside mapped __LINKEDIT");
    }
    const auto trie_offset =
        linkedit->virtual_address - mapping.guest_base() + (offset - linkedit->file_offset);
    if (!byte_range_fits(mapping.size(), trie_offset, size))
    {
        return failure("export trie exceeds mapping");
    }
    return detail::lookup_export_in_trie(Bytes(mapping.host_base() + trie_offset, size), name,
                                         dependency_count, file_offset);
}

} // namespace

auto BoundGraph::find_unwind_sections(uptr pc) const
    -> std::expected<std::optional<UnwindSections>, ParseError>
{
    for (usize index = 0; index < mappings_.size(); ++index)
    {
        const auto& mapping = mappings_[index];
        const auto base = reinterpret_cast<uptr>(mapping.host_base());
        if (pc < base || pc - base >= mapping.size())
        {
            continue;
        }
        const auto& image = inspections_[index];
        const auto offset = pc - base;
        const auto* code = export_segment(mapping, image, offset);
        if (!code || !(code->initial_protection & vm_execute) ||
            offset - (code->virtual_address - mapping.guest_base()) >= code->file_size)
        {
            return std::nullopt;
        }
        const auto text = std::ranges::find(image.segments, "__TEXT", &Segment::name);
        constexpr usize mach_header_size = 32;
        if (text == image.segments.end() || !(text->initial_protection & vm_read) ||
            text->file_offset != 0 || text->file_size < mach_header_size ||
            text->virtual_address < mapping.guest_base())
        {
            return std::unexpected(ParseError{ErrorCode::malformed, image.slice_offset,
                                              "unwind image has no mapped __TEXT header"});
        }
        const auto text_offset = text->virtual_address - mapping.guest_base();
        if (!byte_range_fits(mapping.size(), text_offset, text->file_size))
        {
            return std::unexpected(ParseError{ErrorCode::malformed, image.slice_offset,
                                              "unwind image __TEXT exceeds mapping"});
        }
        UnwindSections result{index, mapping.host_base() + text_offset, {}, {}};
        for (const auto& section : text->sections)
        {
            auto* bytes = &result.compact_unwind;
            if (section.name == "__eh_frame")
            {
                bytes = &result.eh_frame;
            }
            else if (section.name != "__unwind_info")
            {
                continue;
            }
            if (section.size == 0)
            {
                continue;
            }
            if (!bytes->empty() || section.segment_name != "__TEXT" || !section.has_file_contents ||
                section.address < text->virtual_address ||
                section.address - text->virtual_address != section.file_offset ||
                !byte_range_fits(text->file_size, section.file_offset, section.size))
            {
                return std::unexpected(ParseError{
                    ErrorCode::malformed, image.slice_offset + section.file_offset,
                    "unwind section is duplicated or not backed by mapped __TEXT bytes"});
            }
            *bytes = Bytes(result.mach_header + section.file_offset, section.size);
        }
        return result;
    }
    return std::nullopt;
}

BoundGraph::BoundGraph(DependencyGraph graph, std::vector<MappedImage> mappings,
                       std::vector<Inspection> inspections, InitializerPlan initializers,
                       MainEntryPlan main_entry, std::vector<BoundClassImport> class_imports,
                       std::vector<BoundObjcDataImport> objc_data_imports,
                       std::vector<HostExports> host_exports,
                       std::vector<detail::ImageQueries> queries,
                       std::unique_ptr<detail::MissingLazyTraps> lazy_traps) noexcept
    : graph_(std::move(graph)), mappings_(std::move(mappings)),
      inspections_(std::move(inspections)), initializers_(std::move(initializers)),
      main_entry_(std::move(main_entry)), class_imports_(std::move(class_imports)),
      objc_data_imports_(std::move(objc_data_imports)), host_exports_(std::move(host_exports)),
      queries_(std::move(queries)), lazy_traps_(std::move(lazy_traps))
{
}

BoundGraph::BoundGraph(BoundGraph&&) noexcept = default;
BoundGraph& BoundGraph::operator=(BoundGraph&&) noexcept = default;
BoundGraph::~BoundGraph() = default;

auto BoundGraph::missing_lazy_imports() const noexcept -> std::span<const MissingLazyImport>
{
    return lazy_traps_ ? lazy_traps_->imports() : std::span<const MissingLazyImport>{};
}

std::expected<std::byte*, ParseError>
BoundGraph::writable_export(usize image_index, std::string_view name, usize width) const
{
    const auto failure = [&](std::string_view reason)
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_binding, 0,
                                          std::string(name) + ": " + std::string(reason)});
    };
    if (image_index >= mappings_.size() || width == 0)
    {
        return failure("invalid image index or write size");
    }
    const auto& image = inspections_[image_index];
    const auto& mapping = mappings_[image_index];
    auto symbol =
        mapped_export(mapping, image, graph_.images[image_index].dependencies.size(), name);
    if (!symbol)
    {
        return std::unexpected(std::move(symbol.error()));
    }
    if (!*symbol)
    {
        return std::unexpected(ParseError{ErrorCode::unresolved_symbol, 0,
                                          "missing data export: " + std::string(name)});
    }
    if ((*symbol)->kind != ExportKind::regular || (*symbol)->resolver_offset)
    {
        return failure("missing regular data export");
    }
    const auto target = (*symbol)->value;
    for (const auto& segment : image.segments)
    {
        if ((segment.initial_protection & (vm_read | vm_write)) != (vm_read | vm_write) ||
            segment.virtual_address < mapping.guest_base())
        {
            continue;
        }
        const auto start = segment.virtual_address - mapping.guest_base();
        if (target >= start && byte_range_fits(segment.virtual_size, target - start, width))
        {
            return mapping.host_base() + target;
        }
    }
    return failure("provider slot does not fit in writable data");
}

auto BoundGraph::find_direct_export(usize index, std::string_view name) const
    -> std::expected<uptr, ParseError>
{
    const auto& node = graph_.images[index];
    if (node.host_provided)
    {
        const auto& exports = host_exports_[index];
        const auto found = std::ranges::find(exports, name, &HostExports::value_type::first);
        return found != exports.end() ? found->second : 0;
    }
    const auto& image = inspections_[index];
    if (!image.exports_trie)
    {
        return 0;
    }
    const auto& mapping = mappings_[index];
    auto symbol = mapped_export(mapping, image, node.dependencies.size(), name);
    if (!symbol)
    {
        return std::unexpected(std::move(symbol.error()));
    }
    if (!*symbol)
    {
        return 0;
    }
    const auto& entry = **symbol;
    if (entry.kind != ExportKind::regular || entry.resolver_offset ||
        !export_segment(mapping, image, entry.value))
    {
        return std::unexpected(ParseError{ErrorCode::unsupported_binding, image.slice_offset,
                                          "unsupported mapped export: " + std::string(name)});
    }
    return reinterpret_cast<uptr>(mapping.host_base() + entry.value);
}

auto BoundGraph::find_export(std::string_view name) const -> std::expected<uptr, ParseError>
{
    for (usize index = 0; index < graph_.images.size(); ++index)
    {
        auto address = find_direct_export(index, name);
        if (!address || *address != 0)
        {
            return address;
        }
    }
    return 0;
}

auto BoundGraph::find_export(usize root_image, std::string_view name) const
    -> std::expected<uptr, ParseError>
{
    if (root_image >= graph_.images.size())
    {
        return std::unexpected(
            ParseError{ErrorCode::unsupported_binding, 0, "invalid root image index"});
    }
    for (const auto index : dependency_search_order(graph_, root_image))
    {
        auto address = find_direct_export(index, name);
        if (!address || *address != 0)
        {
            return address;
        }
    }
    return 0;
}

std::expected<BoundGraph, ParseError> bind_graph(const std::filesystem::path& entry,
                                                 const std::filesystem::path& allowed_root)
{
    return bind_graph(entry, allowed_root, AbsoluteInstallNames::host_paths);
}

std::expected<BoundGraph, ParseError> bind_graph(const std::filesystem::path& entry,
                                                 const std::filesystem::path& allowed_root,
                                                 AbsoluteInstallNames absolute_names)
{
    return bind_graph(entry, allowed_root, absolute_names, {});
}

std::expected<BoundGraph, ParseError> bind_graph(const std::filesystem::path& entry,
                                                 const std::filesystem::path& allowed_root,
                                                 AbsoluteInstallNames absolute_names,
                                                 std::span<const HostImage> host_images)
{
    return bind_graph(entry, allowed_root, absolute_names, host_images, nullptr);
}

std::expected<BoundGraph, ParseError> bind_graph(const std::filesystem::path& entry,
                                                 const std::filesystem::path& allowed_root,
                                                 AbsoluteInstallNames absolute_names,
                                                 std::span<const HostImage> host_images,
                                                 MissingLazyHandler on_missing_call)
{
    return detail::GraphBinder::bind(entry, allowed_root, absolute_names, host_images,
                                     detail::max_source_bytes, detail::max_legacy_reread_bytes,
                                     on_missing_call);
}

auto detail::GraphBinder::bind(const std::filesystem::path& entry,
                               const std::filesystem::path& allowed_root,
                               AbsoluteInstallNames absolute_names,
                               std::span<const HostImage> host_images, u64 source_budget,
                               u64 reread_budget, MissingLazyHandler on_missing_call)
    -> std::expected<BoundGraph, ParseError>
{
    std::vector<std::string_view> host_names;
    std::unordered_map<std::string_view, HostSymbols> host_symbols;
    std::unordered_map<std::string_view, const HostImage*> hosts_by_name;
    for (const auto& host : host_images)
    {
        hosts_by_name.emplace(host.install_name, &host);
        auto [entry_symbols, inserted] = host_symbols.try_emplace(host.install_name);
        bool valid = inserted && !host.install_name.empty() &&
                     (!host.deferred || (host.symbols.empty() && !host.resolve));
        for (const auto& symbol : host.symbols)
        {
            valid = valid && !symbol.name.empty() && symbol.address != 0 &&
                    entry_symbols->second.try_emplace(symbol.name, &symbol).second;
        }
        if (!valid)
        {
            return std::unexpected(ParseError{ErrorCode::unsupported_binding, 0,
                                              "invalid or duplicate host image or symbol: " +
                                                  std::string(host.install_name)});
        }
        host_names.push_back(host.install_name);
    }
    // Discovery keeps only fingerprints and dependency paths; staging trusts only a
    // matching, freshly inspected slice, including its original container headers.
    detail::DependencySources sources;
    auto graph = detail::discover_dependency_sources(entry, allowed_root, sources, absolute_names,
                                                     host_names);
    if (!graph)
    {
        return std::unexpected(std::move(graph.error()));
    }
    std::vector<std::optional<MappedImage>> staged(graph->images.size());
    std::vector<Inspection> inspections(graph->images.size());
    std::vector<std::pair<usize, detail::IntelTlvLayout>> tlv_layouts;
    std::vector<RetainedExportTrie> export_data(graph->images.size());
    std::vector<WeakUses> weak_uses(graph->images.size());
    auto providers = plan_providers(*graph, sources.staging_order);
    std::vector<BoundGraph::HostExports> host_exports(graph->images.size());
    InitializerPlan initializers;
    MainEntryPlan main_entry;
    std::vector<BoundClassImport> class_imports;
    std::vector<BoundObjcDataImport> objc_data_imports;
    std::uint64_t remaining_span = max_image_span;
    u64 remaining_source = std::min(source_budget, detail::max_source_bytes);
    std::vector<detail::ImageQueries> queries(graph->images.size());
    u64 remaining_metadata =
        max_graph_metadata_bytes - queries.capacity() * sizeof(queries.front());
    usize remaining_reexport_probes = max_graph_reexport_probes;
    LegacyLookup legacy(*graph, sources.authorities,
                        std::min(reread_budget, max_legacy_reread_bytes));
    std::unique_ptr<detail::MissingLazyTraps> lazy_traps;
    if (on_missing_call)
    {
        lazy_traps = std::make_unique<detail::MissingLazyTraps>(on_missing_call);
    }
    std::vector<std::vector<Region>> reserved_regions(graph->images.size());
    for (const auto& [index, stage, reserve_only] : staging_steps(sources.staging_order, providers))
    {
        const auto& node = graph->images[index];
        if (node.host_provided)
        {
            if (staged[index])
            {
                continue;
            }
            staged[index].emplace(detail::ImageStager::host_placeholder());
            const auto& host = *hosts_by_name.find(node.path.native())->second;
            providers[index].view.emplace(*staged[index], inspections[index], Bytes{}, 0,
                                          &host_symbols.at(host.install_name), &host);
            auto& exports = host_exports[index];
            exports.reserve(host.symbols.size());
            for (const auto& symbol : host.symbols)
            {
                exports.emplace_back(symbol.name, symbol.address);
            }
            continue;
        }
        const auto with_path = [&](ParseError error)
        {
            error.message = node.path.string() + ": " + error.message;
            return std::unexpected(std::move(error));
        };
        auto file = sources.authorities.open(node.path);
        if (!file)
        {
            return with_path(std::move(file.error()));
        }
        detail::SourceDigest digest;
        const auto slice_budget = std::min(remaining_source, sources.images[index].slice_size);
        legacy.set_budget(remaining_source - slice_budget);
        auto source = detail::read_image_source(*file, {}, slice_budget, &digest,
                                                sources.images[index].slice_size);
        if (!source)
        {
            return with_path(std::move(source.error()));
        }
        const auto& image = source->inspection;
        if (digest != sources.images[index].digest)
        {
            return with_path({ErrorCode::io, image.slice_offset,
                              "Mach-O source changed since dependency discovery"});
        }
        auto& mapping = staged[index];
        const bool was_reserved = mapping.has_value();
        const auto metadata_bytes = was_reserved ? 0 : inspection_storage(image);
        if (metadata_bytes > remaining_metadata)
        {
            return with_path({ErrorCode::dependency_limit, image.slice_offset,
                              "graph inspection metadata exceeds size limit"});
        }
        remaining_metadata -= metadata_bytes;
        if (sources.has_weak_writes && (image.flags & mh_weak_defines) != 0)
        {
            providers[index].last_use = sources.staging_order.size();
        }
        auto& regions = reserved_regions[index];
        if (!was_reserved)
        {
            auto reservation = detail::ImageStager::reserve(image, remaining_span, regions);
            if (!reservation)
            {
                return with_path(std::move(reservation.error()));
            }
            remaining_span -= reservation->size();
            mapping.emplace(std::move(*reservation));
        }
        const auto publish_exports = [&](bool keep) -> std::expected<void, ParseError>
        {
            auto& retained = export_data[index];
            LegacyTables tables{};
            if (keep)
            {
                if (image.exports_trie.value_or(LinkEditData{}).size == 0 &&
                    source->symbols.symbol_count != 0)
                {
                    auto verified = fingerprint_tables(*source);
                    if (!verified)
                    {
                        return with_path(std::move(verified.error()));
                    }
                    tables = *verified;
                }
                retained.retain(*source, remaining_source, legacy);
            }
            inspections[index] = std::move(source->inspection);
            providers[index].view.emplace(*mapping, inspections[index], retained.view(),
                                          node.dependencies.size(), nullptr, nullptr, tables);
            return {};
        };
        if (reserve_only)
        {
            auto status = publish_exports(true);
            if (!status)
            {
                return std::unexpected(std::move(status.error()));
            }
            continue;
        }
        auto fixups = decode_fixups(source->slice.view(), image, false);
        if (!fixups)
        {
            return with_path(std::move(fixups.error()));
        }
        std::vector<std::optional<usize>> ordinals;
        ordinals.reserve(node.dependencies.size());
        for (const auto& edge : node.dependencies)
        {
            ordinals.push_back(edge.image_index);
        }
        std::optional<LazyFallback> fallback;
        if (lazy_traps)
        {
            fallback.emplace(*lazy_traps, *graph, index, remaining_metadata);
        }
        // Discovery retained the weak providers only if it saw this image's weak lookups.
        const bool chained_weak = sources.has_weak_writes && image.chained_fixups;
        auto binds = resolve_binds(*fixups, ordinals, providers, image.slice_offset,
                                   remaining_reexport_probes, &legacy,
                                   fallback ? &*fallback : nullptr, chained_weak);
        if (!binds)
        {
            return with_path(std::move(binds.error()));
        }
        if (chained_weak ||
            (sources.has_weak_writes && image.dyld_info && image.dyld_info->weak_bind.size != 0))
        {
            auto uses =
                collect_weak_uses(*fixups, chained_weak, remaining_metadata, image.slice_offset);
            if (!uses)
            {
                return with_path(std::move(uses.error()));
            }
            weak_uses[index] = std::move(*uses);
        }
        for (usize other = 0; other < providers.size(); ++other)
        {
            if (providers[other].last_use == stage)
            {
                providers[other].view.reset();
                legacy.release(other);
                auto& retained = export_data[other];
                remaining_source += retained.storage.size();
                retained = {};
            }
        }
        auto populated = detail::ImageStager::populate(
            *mapping, source->slice.view(), image.slice_offset, regions, fixups->rebases, *binds);
        regions.clear();
        if (!populated)
        {
            return with_path(std::move(populated.error()));
        }
        // dyld writes every chained fixup in place, so it cannot bind a read-only slot either.
        // The graph writes these after the segment has its final protection, and requires
        // write access whatever the lookup later finds.
        if (chained_weak &&
            !std::ranges::all_of(weak_uses[index].slots,
                                 [&](const ChainedBind& slot)
                                 {
                                     const auto* segment =
                                         export_segment(*mapping, image, slot.location);
                                     return segment && (segment->initial_protection & vm_write);
                                 }))
        {
            return with_path({ErrorCode::unsupported_binding, image.slice_offset,
                              "chained weak lookup slot is outside writable data"});
        }
        auto tlv = detail::plan_intel_tlv(image, *mapping, *fixups, remaining_metadata);
        if (!tlv)
        {
            return with_path(std::move(tlv.error()));
        }
        const auto bootstrap_binds = static_cast<usize>(
            std::ranges::count(*binds, intel_tlv_bootstrap_export().address, &ResolvedBind::value));
        if (bootstrap_binds != (*tlv ? (**tlv).descriptors.size() : 0))
        {
            return with_path({ErrorCode::unsupported_binding, image.slice_offset,
                              "__tlv_bootstrap bind outside a TLV descriptor"});
        }
        if (*tlv)
        {
            tlv_layouts.emplace_back(index, std::move(**tlv));
        }
        for (const auto& segment : image.segments)
        {
            for (const auto& section : segment.sections)
            {
                const bool classrefs = section.name == "__objc_classrefs";
                if ((!classrefs && section.name != "__objc_data") ||
                    section.address < mapping->guest_base())
                {
                    continue;
                }
                constexpr std::string_view class_prefix = "_OBJC_CLASS_$_";
                constexpr std::string_view metaclass_prefix = "_OBJC_METACLASS_$_";
                const auto begin = section.address - mapping->guest_base();
                for (auto bind =
                         std::ranges::lower_bound(fixups->binds, begin, {}, &ChainedBind::location);
                     bind != fixups->binds.end() &&
                     byte_range_fits(section.size, bind->location - begin, sizeof(std::uint64_t));
                     ++bind)
                {
                    const auto& import = fixups->imports[bind->import_index];
                    const std::string_view symbol = import.symbol;
                    const auto slot = static_cast<std::size_t>(bind - fixups->binds.begin());
                    const auto target = (*binds)[slot].value;
                    if (import.weak_import || import.addend != 0 || bind->inline_addend != 0 ||
                        (lazy_traps && lazy_traps->contains(target)))
                    {
                        continue;
                    }
                    const bool metaclass = !classrefs && symbol.starts_with(metaclass_prefix);
                    const auto prefix = metaclass ? metaclass_prefix : class_prefix;
                    if (!symbol.starts_with(prefix) || symbol.size() == prefix.size())
                    {
                        continue;
                    }
                    const auto provider = (*binds)[slot].provider_index;
                    const auto name = symbol.substr(prefix.size());
                    bool appended;
                    if (classrefs)
                    {
                        appended = detail::append_objc_import(
                            class_imports, {index, bind->location, provider, {}, target}, name,
                            remaining_metadata);
                    }
                    else
                    {
                        const auto kind = metaclass ? ObjcDataBindKind::metaclass
                                                    : ObjcDataBindKind::class_object;
                        appended = detail::append_objc_import(
                            objc_data_imports, {index, bind->location, provider, {}, kind, target},
                            name, remaining_metadata);
                    }
                    if (!appended)
                    {
                        return with_path({ErrorCode::dependency_limit, image.slice_offset,
                                          "graph Objective-C imports exceed metadata limit"});
                    }
                }
            }
        }
        if (initializers)
        {
            auto plan = detail::append_initializers(*initializers, index, image, *mapping, *fixups);
            if (!plan)
            {
                initializers = with_path(std::move(plan.error()));
            }
        }
        if (index == 0)
        {
            main_entry = plan_main_entry(image, *mapping);
            if (!main_entry)
            {
                main_entry = with_path(std::move(main_entry.error()));
            }
        }
        auto image_queries = detail::prepare_image_queries(
            was_reserved ? inspections[index] : image, *source, *mapping, remaining_metadata);
        if (!image_queries)
        {
            return with_path(std::move(image_queries.error()));
        }
        queries[index] = std::move(*image_queries);
        if (!was_reserved)
        {
            auto status = publish_exports(providers[index].last_use > stage);
            if (!status)
            {
                return std::unexpected(std::move(status.error()));
            }
        }
    }
    if (sources.has_weak_writes)
    {
        legacy.set_budget(remaining_source);
        const auto order = weak_provider_order(*graph, inspections);
        for (const auto index : sources.staging_order)
        {
            auto status =
                apply_weak_uses(weak_uses[index], *staged[index], order, providers,
                                inspections[index].slice_offset, legacy, remaining_reexport_probes);
            if (!status)
            {
                auto error = std::move(status.error());
                error.message = graph->images[index].path.string() + ": " + error.message;
                return std::unexpected(std::move(error));
            }
        }
        const auto finish_objc_imports = [&](auto& records)
        {
            for (auto& record : records)
            {
                if (record.provider_index != pending_weak_provider)
                {
                    continue;
                }
                const auto& uses = weak_uses[record.image_index];
                const auto slot = std::ranges::lower_bound(uses.slots, record.slot_offset, {},
                                                           &ChainedBind::location);
                if (slot == uses.slots.end() || slot->location != record.slot_offset)
                {
                    return false;
                }
                const auto& target = *uses.imports[slot->import_index].winner;
                record.provider_index = target.provider_index;
                record.target = reinterpret_cast<uptr>(target.host_base + target.offset);
            }
            return true;
        };
        if (!finish_objc_imports(class_imports) || !finish_objc_imports(objc_data_imports))
        {
            return std::unexpected(ParseError{ErrorCode::unsupported_binding, 0,
                                              "missing weak bind for Objective-C import"});
        }
    }
    // Weak binds in __thread_data must be complete before taking its snapshot.
    for (const auto& [index, layout] : tlv_layouts)
    {
        try
        {
            staged[index]->tlv_storage_ = detail::install_intel_tlv(layout);
        }
        catch (const std::system_error& error)
        {
            return std::unexpected(
                ParseError{ErrorCode::mapping_failed, inspections[index].slice_offset,
                           graph->images[index].path.string() + ": " + error.what()});
        }
    }
    if (lazy_traps)
    {
        if (auto sealed = lazy_traps->seal(); !sealed)
        {
            return std::unexpected(std::move(sealed.error()));
        }
    }
    std::vector<MappedImage> mappings;
    mappings.reserve(staged.size());
    for (auto& mapping : staged)
    {
        mappings.push_back(std::move(*mapping));
    }
    return BoundGraph(std::move(*graph), std::move(mappings), std::move(inspections),
                      std::move(initializers), std::move(main_entry), std::move(class_imports),
                      std::move(objc_data_imports), std::move(host_exports), std::move(queries),
                      std::move(lazy_traps));
}

} // namespace logic_compat::macho
