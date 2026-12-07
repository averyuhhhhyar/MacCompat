// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/byte_range.hpp>
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/macho/inspection_snapshot.hpp>
#include <logic_compat/macho/inspector.hpp>
#include <logic_compat/types.hpp>

#include "macho_file_internal.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <linux/openat2.h>
#include <openssl/evp.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace logic_compat::macho
{
namespace
{

using Bytes = std::span<const std::byte>;

constexpr u32 mach_magic_32 = 0xfeedface;
constexpr u32 mach_magic_64 = 0xfeedfacf;
constexpr u32 mach_cigam_32 = 0xcefaedfe;
constexpr u32 mach_cigam_64 = 0xcffaedfe;
constexpr u32 fat_magic = 0xcafebabe;
constexpr u32 fat_magic_64 = 0xcafebabf;
constexpr u32 fat_cigam = 0xbebafeca;
constexpr u32 fat_cigam_64 = 0xbfbafeca;
constexpr u32 cpu_type_x86_64 = 0x01000007;
constexpr u32 max_graph_architectures = 256;
constexpr u32 lc_segment_64 = 0x19;
constexpr u32 lc_symtab = 0x02;
constexpr u32 lc_dysymtab = 0x0b;
constexpr u32 lc_unixthread = 0x05;
constexpr u32 lc_load_dylib = 0x0c;
constexpr u32 lc_id_dylib = 0x0d;
constexpr u32 lc_load_dylinker = 0x0e;
constexpr u32 lc_routines = 0x11;
constexpr u32 lc_routines_64 = 0x1a;
constexpr u32 lc_load_weak_dylib = 0x80000018;
constexpr u32 lc_reexport_dylib = 0x8000001f;
constexpr u32 lc_load_upward_dylib = 0x80000023;
constexpr u32 lc_lazy_load_dylib = 0x20;
constexpr u32 lc_dyld_info = 0x22;
constexpr u32 lc_dyld_info_only = 0x80000022;
constexpr u32 lc_uuid = 0x1b;
constexpr u32 lc_rpath = 0x8000001c;
constexpr u32 lc_code_signature = 0x1d;
constexpr u32 lc_version_min_macosx = 0x24;
constexpr u32 lc_main = 0x80000028;
constexpr u32 lc_build_version = 0x32;
constexpr u32 lc_dyld_exports_trie = 0x80000033;
constexpr u32 lc_dyld_chained_fixups = 0x80000034;
constexpr u32 cpu_subtype_capability_mask = 0xff000000;
constexpr u32 section_type_mask = 0x000000ff;
constexpr u32 section_zero_fill = 0x01;
constexpr u32 section_gb_zero_fill = 0x0c;
constexpr u32 section_thread_local_zero_fill = 0x12;

using ByteOrder = std::endian;

ParseError malformed(std::string message, u64 offset)
{
    return {ErrorCode::malformed, offset, std::move(message)};
}

std::unexpected<ParseError> failure(ErrorCode code, u64 offset, std::string message)
{
    return std::unexpected(ParseError{code, offset, std::move(message)});
}

auto read_u32(Bytes bytes, usize offset, ByteOrder order) noexcept -> u32
{
    return decode_integer<u32>(bytes.subspan(offset).first<sizeof(u32)>(), order);
}

auto read_u64(Bytes bytes, usize offset, ByteOrder order) noexcept -> u64
{
    return decode_integer<u64>(bytes.subspan(offset).first<sizeof(u64)>(), order);
}

std::string fixed_string(Bytes bytes)
{
    const auto end = std::find(bytes.begin(), bytes.end(), std::byte{0});
    std::string result;
    result.reserve(static_cast<usize>(end - bytes.begin()));
    for (auto current = bytes.begin(); current != end; ++current)
    {
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(*current)));
    }
    return result;
}

std::expected<std::string, ParseError> command_string(Bytes command, u32 string_offset,
                                                      u64 absolute_offset,
                                                      std::string_view description,
                                                      usize minimum_offset)
{
    if (string_offset < minimum_offset || string_offset >= command.size())
    {
        return std::unexpected(
            malformed(std::string(description) + " string offset is outside its load command",
                      absolute_offset + 8));
    }

    const auto first = command.begin() + string_offset;
    const auto end = std::find(first, command.end(), std::byte{0});
    if (end == command.end())
    {
        return std::unexpected(malformed(std::string(description) + " string is not NUL-terminated",
                                         absolute_offset + string_offset));
    }

    return fixed_string(Bytes(first, end));
}

Architecture make_architecture(u32 cpu_type, u32 cpu_subtype)
{
    const auto subtype = cpu_subtype & ~cpu_subtype_capability_mask;
    std::string name = "unknown";
    if (cpu_type == cpu_type_x86_64)
    {
        if (subtype == 3)
        {
            name = "x86_64";
        }
        else if (subtype == 8)
        {
            name = "x86_64h";
        }
    }
    else if (cpu_type == 7 && subtype == 3)
    {
        name = "i386";
    }
    else if (cpu_type == 0x0100000c && subtype == 0)
    {
        name = "arm64";
    }
    else if (cpu_type == 0x0100000c && subtype == 2)
    {
        name = "arm64e";
    }

    return {cpu_type, cpu_subtype, std::move(name)};
}

std::string file_type_name(u32 file_type)
{
    switch (file_type)
    {
    case 1:
        return "object";
    case 2:
        return "executable";
    case 3:
        return "fixed VM library";
    case 4:
        return "core";
    case 5:
        return "preloaded executable";
    case 6:
        return "dynamic library";
    case 7:
        return "dynamic linker";
    case 8:
        return "bundle";
    case 9:
        return "dynamic library stub";
    case 10:
        return "dSYM";
    case 11:
        return "kernel extension bundle";
    case 12:
        return "fileset";
    default:
        return "unknown (" + std::to_string(file_type) + ")";
    }
}

bool valid_x86_64_subtype(u32 subtype)
{
    const auto masked = subtype & ~cpu_subtype_capability_mask;
    return masked == 3 || masked == 8;
}

struct SelectedSlice
{
    usize index;
    std::vector<SliceInfo> slices;
    std::string container_kind;

    [[nodiscard]] const SliceInfo& info() const
    {
        return slices[index];
    }
};

auto short_read(u64 offset) -> std::unexpected<ParseError>
{
    return failure(ErrorCode::io, offset, "file changed or could not be read completely");
}

auto select_slice(u64 file_size, const auto& read_at, u32 maximum_architectures)
    -> std::expected<SelectedSlice, ParseError>
{
    if (file_size < 4)
    {
        return failure(ErrorCode::not_mach_o, 0, "file is too small to contain a Mach-O magic");
    }
    std::array<std::byte, 32> header{};
    if (!read_at(0, std::span(header).first(std::min<u64>(file_size, header.size()))))
    {
        return short_read(0);
    }

    const auto magic_little = read_u32(header, 0, ByteOrder::little);
    if (magic_little == mach_magic_32 || magic_little == mach_magic_64)
    {
        if (magic_little == mach_magic_32 && file_size < 28)
        {
            return std::unexpected(malformed("truncated 32-bit Mach-O header", 0));
        }
        if (file_size < 8)
        {
            return std::unexpected(malformed("truncated Mach-O header", 0));
        }
        if (magic_little == mach_magic_32)
        {
            return failure(ErrorCode::unsupported_architecture, 0,
                           "32-bit Mach-O files are not supported");
        }
        if (file_size < 32)
        {
            return std::unexpected(malformed("truncated 64-bit Mach-O header", 0));
        }
        const auto cpu_type = read_u32(header, 4, ByteOrder::little);
        const auto cpu_subtype = read_u32(header, 8, ByteOrder::little);
        const auto architecture = make_architecture(cpu_type, cpu_subtype);
        if (cpu_type != cpu_type_x86_64 || !valid_x86_64_subtype(cpu_subtype))
        {
            return failure(ErrorCode::unsupported_architecture, 4,
                           "unsupported Mach-O CPU architecture");
        }
        return SelectedSlice{0, {{architecture, 0, file_size}}, "thin Mach-O"};
    }

    if (magic_little == mach_cigam_32 || magic_little == mach_cigam_64)
    {
        return failure(ErrorCode::unsupported_byte_order, 0,
                       "big-endian Mach-O files are not supported");
    }

    const auto fat_magic_be = read_u32(header, 0, ByteOrder::big);
    if (fat_magic_be == fat_cigam || fat_magic_be == fat_cigam_64)
    {
        return failure(ErrorCode::unsupported_byte_order, 0,
                       "byte-swapped universal files are not supported");
    }
    if (fat_magic_be != fat_magic && fat_magic_be != fat_magic_64)
    {
        return failure(ErrorCode::not_mach_o, 0, "unrecognized Mach-O magic");
    }
    if (file_size < 8)
    {
        return std::unexpected(malformed("truncated universal header", 0));
    }

    const bool fat64 = fat_magic_be == fat_magic_64;
    const u32 slice_count = read_u32(header, 4, ByteOrder::big);
    const u64 entry_size = fat64 ? 32 : 20;
    const u64 table_size = static_cast<u64>(slice_count) * entry_size;
    if (!byte_range_fits(file_size, 8, table_size))
    {
        return std::unexpected(malformed("universal architecture table exceeds file bounds", 4));
    }
    if (slice_count == 0)
    {
        return std::unexpected(malformed("universal file contains no architecture slices", 4));
    }
    if (slice_count > maximum_architectures)
    {
        return failure(ErrorCode::dependency_limit, 4,
                       "universal architecture count exceeds graph limit");
    }

    const u64 table_end = 8 + table_size;
    std::vector<SliceInfo> slices;
    std::vector<std::pair<u64, u64>> ranges;
    for (u32 index = 0; index < slice_count; ++index)
    {
        const auto entry_offset = static_cast<u64>(8) + static_cast<u64>(index) * entry_size;
        std::array<std::byte, 32> entry{};
        if (!read_at(entry_offset, std::span(entry).first(entry_size)))
        {
            return short_read(entry_offset);
        }
        const auto cpu_type = read_u32(entry, 0, ByteOrder::big);
        const auto cpu_subtype = read_u32(entry, 4, ByteOrder::big);
        const auto offset =
            fat64 ? read_u64(entry, 8, ByteOrder::big) : read_u32(entry, 8, ByteOrder::big);
        const auto size =
            fat64 ? read_u64(entry, 16, ByteOrder::big) : read_u32(entry, 12, ByteOrder::big);
        const auto alignment = read_u32(entry, fat64 ? 24 : 16, ByteOrder::big);

        if (alignment >= (fat64 ? 64U : 32U))
        {
            return std::unexpected(
                malformed("universal slice alignment exponent is out of range", entry_offset));
        }
        if (size == 0 || offset < table_end || !byte_range_fits(file_size, offset, size))
        {
            return std::unexpected(
                malformed("universal slice has an invalid file extent", entry_offset + 8));
        }
        if (alignment != 0 && (offset & ((u64{1} << alignment) - 1)) != 0)
        {
            return std::unexpected(
                malformed("universal slice does not satisfy its declared alignment",
                          entry_offset + (fat64 ? 24 : 16)));
        }

        if (size < 28)
        {
            return std::unexpected(
                malformed("universal slice is too small for a Mach-O header", offset));
        }
        std::array<std::byte, 12> slice{};
        if (!read_at(offset, slice))
        {
            return short_read(offset);
        }
        const auto slice_magic = read_u32(slice, 0, ByteOrder::little);
        if (slice_magic != mach_magic_32 && slice_magic != mach_magic_64)
        {
            return std::unexpected(
                malformed("universal slice does not contain a little-endian Mach-O image", offset));
        }
        if (slice_magic == mach_magic_64 && size < 32)
        {
            return std::unexpected(malformed("truncated 64-bit universal slice header", offset));
        }
        if (read_u32(slice, 4, ByteOrder::little) != cpu_type ||
            read_u32(slice, 8, ByteOrder::little) != cpu_subtype)
        {
            return std::unexpected(malformed(
                "universal slice CPU type does not match its architecture entry", offset + 4));
        }

        slices.push_back({make_architecture(cpu_type, cpu_subtype), offset, size});
        ranges.emplace_back(offset, offset + size);
    }

    std::vector<std::pair<u32, u32>> architecture_keys;
    architecture_keys.reserve(slices.size());
    for (const auto& slice : slices)
    {
        const auto& arch = slice.architecture;
        architecture_keys.emplace_back(arch.cpu_type,
                                       arch.cpu_subtype & ~cpu_subtype_capability_mask);
    }
    std::ranges::sort(architecture_keys);
    if (std::ranges::adjacent_find(architecture_keys) != architecture_keys.end())
    {
        return std::unexpected(malformed("universal file contains duplicate architectures", 4));
    }

    std::ranges::sort(ranges);
    for (usize index = 1; index < ranges.size(); ++index)
    {
        if (ranges[index].first < ranges[index - 1].second)
        {
            return std::unexpected(
                malformed("universal architecture slices overlap", ranges[index].first));
        }
    }

    std::optional<usize> selected;
    for (usize index = 0; index < slices.size(); ++index)
    {
        const auto& slice = slices[index];
        if (slice.architecture.cpu_type != cpu_type_x86_64 ||
            !valid_x86_64_subtype(slice.architecture.cpu_subtype))
        {
            continue;
        }
        if (!selected || (slice.architecture.cpu_subtype & ~cpu_subtype_capability_mask) == 3)
        {
            selected = index;
        }
    }
    if (!selected)
    {
        return failure(ErrorCode::unsupported_architecture, 0,
                       "universal file has no supported x86_64 slice");
    }
    return SelectedSlice{*selected, std::move(slices),
                         fat64 ? "64-bit universal Mach-O" : "universal Mach-O"};
}

std::expected<void, ParseError> parse_symbols(Bytes slice, u64 slice_file_offset,
                                              const detail::SymbolTable& table, Options options,
                                              Inspection& inspection)
{
    const auto symbol_bytes = static_cast<u64>(table.symbol_count) * 16;
    if (!byte_range_fits(slice.size(), table.symbol_offset, symbol_bytes) ||
        !byte_range_fits(slice.size(), table.string_offset, table.string_size))
    {
        return std::unexpected(malformed("symbol or string table exceeds slice bounds",
                                         slice_file_offset + table.symbol_offset));
    }

    const auto strings = slice.subspan(table.string_offset, table.string_size);
    // Suffixes may share a terminator. Validating them need not rescan the pool per nlist.
    const auto terminated = std::find(strings.rbegin(), strings.rend(), std::byte{0}).base();
    inspection.symbol_count = table.symbol_count;
    if (options.collect_symbols)
    {
        inspection.symbols.reserve(std::min<usize>(table.symbol_count, options.maximum_symbols));
    }

    for (u32 index = 0; index < table.symbol_count; ++index)
    {
        const auto entry_offset =
            static_cast<u64>(table.symbol_offset) + static_cast<u64>(index) * 16;
        const auto entry = slice.subspan(static_cast<usize>(entry_offset), 16);
        const auto string_index = read_u32(entry, 0, ByteOrder::little);
        const auto type = std::to_integer<u8>(entry[4]);
        const auto section = std::to_integer<u8>(entry[5]);
        const auto description = decode_integer<u16>(entry.subspan<6, 2>(), ByteOrder::little);
        const auto value = read_u64(entry, 8, ByteOrder::little);
        const bool store_symbol =
            options.collect_symbols && inspection.symbols.size() < options.maximum_symbols;

        if (string_index >= strings.size() && string_index != 0)
        {
            return std::unexpected(malformed("symbol string index " + std::to_string(string_index) +
                                                 " exceeds string table size " +
                                                 std::to_string(strings.size()),
                                             slice_file_offset + entry_offset));
        }
        std::string name;
        if (string_index != 0)
        {
            const auto first = strings.begin() + string_index;
            if (first >= terminated)
            {
                return std::unexpected(
                    malformed("symbol name is not NUL-terminated",
                              slice_file_offset + table.string_offset + string_index));
            }
            if (store_symbol)
            {
                const auto end = std::find(first, terminated, std::byte{0});
                name = fixed_string(Bytes(first, end));
            }
        }

        if (store_symbol)
        {
            inspection.symbols.push_back({std::move(name), type, section, description, value});
        }
        else if (options.collect_symbols)
        {
            inspection.symbols_truncated = true;
        }
    }
    return {};
}

std::expected<Inspection, ParseError> parse_thin(Bytes slice, SelectedSlice selected,
                                                 Options options,
                                                 detail::SymbolTable* validated_symbols = nullptr)
{
    const auto& declared = selected.info();
    const auto slice_file_offset = declared.offset;
    if (slice.size() < 4)
    {
        return std::unexpected(malformed("truncated Mach-O magic", slice_file_offset));
    }
    const auto magic = read_u32(slice, 0, ByteOrder::little);
    if (magic == mach_magic_32)
    {
        return failure(ErrorCode::unsupported_architecture, slice_file_offset,
                       "32-bit Mach-O files are not supported");
    }
    if (magic != mach_magic_64)
    {
        if (magic == mach_cigam_32 || magic == mach_cigam_64)
        {
            return failure(ErrorCode::unsupported_byte_order, slice_file_offset,
                           "big-endian Mach-O files are not supported");
        }
        return std::unexpected(
            malformed("selected slice has an invalid Mach-O magic", slice_file_offset));
    }
    if (slice.size() < 32)
    {
        return std::unexpected(malformed("truncated 64-bit Mach-O header", slice_file_offset));
    }

    const auto cpu_type = read_u32(slice, 4, ByteOrder::little);
    const auto cpu_subtype = read_u32(slice, 8, ByteOrder::little);
    if (cpu_type != declared.architecture.cpu_type ||
        cpu_subtype != declared.architecture.cpu_subtype)
    {
        return failure(ErrorCode::io, slice_file_offset + 4,
                       "selected slice architecture changed while reading");
    }
    const auto file_type = read_u32(slice, 12, ByteOrder::little);
    const auto command_count = read_u32(slice, 16, ByteOrder::little);
    const auto command_bytes = read_u32(slice, 20, ByteOrder::little);
    const auto flags = read_u32(slice, 24, ByteOrder::little);
    if (!byte_range_fits(slice.size(), 32, command_bytes))
    {
        return std::unexpected(
            malformed("load command region exceeds slice bounds", slice_file_offset + 20));
    }
    if (command_count > command_bytes / 8)
    {
        return std::unexpected(
            malformed("load command count cannot fit in the declared command region",
                      slice_file_offset + 16));
    }

    Inspection inspection{};
    inspection.container_kind = std::move(selected.container_kind);
    inspection.file_type = file_type_name(file_type);
    inspection.architecture = make_architecture(cpu_type, cpu_subtype);
    inspection.slice_offset = slice_file_offset;
    inspection.slice_size = declared.size;
    inspection.flags = flags;
    inspection.load_command_count = command_count;
    inspection.slices = std::move(selected.slices);

    std::optional<detail::SymbolTable> symbol_table;
    std::optional<detail::SymbolGroups> groups;
    const auto command_end = u64{32} + command_bytes;
    u64 command_offset = 32;
    for (u32 index = 0; index < command_count; ++index)
    {
        const auto remaining = command_end - command_offset;
        if (remaining < 8)
        {
            return std::unexpected(
                malformed("truncated load command header", slice_file_offset + command_offset));
        }
        const auto command =
            slice.subspan(static_cast<usize>(command_offset), static_cast<usize>(remaining));
        const auto command_id = read_u32(command, 0, ByteOrder::little);
        const auto command_size = read_u32(command, 4, ByteOrder::little);
        if (command_size < 8 || command_size % 8 != 0 || command_size > remaining)
        {
            return std::unexpected(malformed("invalid load command size or alignment",
                                             slice_file_offset + command_offset + 4));
        }

        const auto command_view = command.first(command_size);
        switch (command_id)
        {
        case lc_segment_64:
        {
            constexpr u32 segment_size = 72;
            constexpr u32 section_size = 80;
            if (command_size < segment_size)
            {
                return std::unexpected(malformed("truncated 64-bit segment command",
                                                 slice_file_offset + command_offset));
            }
            const auto section_count = read_u32(command_view, 64, ByteOrder::little);
            const auto available_section_bytes = command_size - segment_size;
            if (section_count > available_section_bytes / section_size)
            {
                return std::unexpected(malformed("segment section array exceeds its load command",
                                                 slice_file_offset + command_offset + 64));
            }

            Segment segment{};
            segment.name = fixed_string(command_view.subspan(8, 16));
            segment.virtual_address = read_u64(command_view, 24, ByteOrder::little);
            segment.virtual_size = read_u64(command_view, 32, ByteOrder::little);
            segment.file_offset = read_u64(command_view, 40, ByteOrder::little);
            segment.file_size = read_u64(command_view, 48, ByteOrder::little);
            segment.maximum_protection = read_u32(command_view, 56, ByteOrder::little);
            segment.initial_protection = read_u32(command_view, 60, ByteOrder::little);
            segment.flags = read_u32(command_view, 68, ByteOrder::little);
            if (!byte_range_fits(slice.size(), segment.file_offset, segment.file_size))
            {
                return std::unexpected(malformed("segment file extent exceeds slice bounds",
                                                 slice_file_offset + command_offset + 40));
            }

            segment.sections.reserve(section_count);
            for (u32 section_index = 0; section_index < section_count; ++section_index)
            {
                const auto section_offset =
                    segment_size + static_cast<u64>(section_index) * section_size;
                const auto section_view =
                    command_view.subspan(static_cast<usize>(section_offset), section_size);
                const auto section_flags = read_u32(section_view, 64, ByteOrder::little);
                const auto section_type = section_flags & section_type_mask;
                const bool has_file_contents = section_type != section_zero_fill &&
                                               section_type != section_gb_zero_fill &&
                                               section_type != section_thread_local_zero_fill;
                const auto section_file_offset = read_u32(section_view, 48, ByteOrder::little);
                const auto section_file_size = read_u64(section_view, 40, ByteOrder::little);
                if (has_file_contents && section_file_size != 0 &&
                    !byte_range_fits(slice.size(), section_file_offset, section_file_size))
                {
                    return std::unexpected(
                        malformed("section file extent exceeds slice bounds",
                                  slice_file_offset + command_offset + section_offset + 48));
                }

                segment.sections.push_back({
                    .name = fixed_string(section_view.first(16)),
                    .segment_name = fixed_string(section_view.subspan(16, 16)),
                    .address = read_u64(section_view, 32, ByteOrder::little),
                    .size = section_file_size,
                    .file_offset = section_file_offset,
                    .alignment = read_u32(section_view, 52, ByteOrder::little),
                    .relocation_offset = read_u32(section_view, 56, ByteOrder::little),
                    .relocation_count = read_u32(section_view, 60, ByteOrder::little),
                    .flags = section_flags,
                    .has_file_contents = has_file_contents,
                });

                const auto relocation_count = read_u32(section_view, 60, ByteOrder::little);
                const auto relocation_offset = read_u32(section_view, 56, ByteOrder::little);
                if (relocation_count != 0 &&
                    !byte_range_fits(slice.size(), relocation_offset,
                                     static_cast<u64>(relocation_count) * 8))
                {
                    return std::unexpected(
                        malformed("section relocation table exceeds slice bounds",
                                  slice_file_offset + command_offset + section_offset + 56));
                }
            }
            inspection.segments.push_back(std::move(segment));
            break;
        }
        case lc_symtab:
            if (command_size < 24)
            {
                return std::unexpected(malformed("truncated symbol table command",
                                                 slice_file_offset + command_offset));
            }
            if (symbol_table)
            {
                return std::unexpected(malformed("duplicate symbol table command",
                                                 slice_file_offset + command_offset));
            }
            symbol_table = detail::SymbolTable{
                read_u32(command_view, 8, ByteOrder::little),
                read_u32(command_view, 12, ByteOrder::little),
                read_u32(command_view, 16, ByteOrder::little),
                read_u32(command_view, 20, ByteOrder::little),
            };
            break;
        case lc_dysymtab:
            if (command_size == 80 && !groups)
            {
                groups = detail::SymbolGroups{read_u32(command_view, 8, ByteOrder::little),
                                              read_u32(command_view, 12, ByteOrder::little),
                                              read_u32(command_view, 16, ByteOrder::little),
                                              read_u32(command_view, 20, ByteOrder::little)};
            }
            else
            {
                // No address symbolization from an ambiguous or malformed partition.
                groups.emplace();
            }
            break;
        case lc_load_dylib:
        case lc_id_dylib:
        case lc_load_weak_dylib:
        case lc_reexport_dylib:
        case lc_load_upward_dylib:
        case lc_lazy_load_dylib:
        {
            if (command_size < 24)
            {
                return std::unexpected(malformed("truncated dynamic library command",
                                                 slice_file_offset + command_offset));
            }
            const auto name_offset = read_u32(command_view, 8, ByteOrder::little);
            auto name = command_string(command_view, name_offset,
                                       slice_file_offset + command_offset, "dynamic library", 24);
            if (!name)
            {
                return std::unexpected(name.error());
            }
            std::string kind = "load";
            if (command_id == lc_id_dylib)
            {
                kind = "id";
            }
            else if (command_id == lc_load_weak_dylib)
            {
                kind = "weak load";
            }
            else if (command_id == lc_reexport_dylib)
            {
                kind = "re-export";
            }
            else if (command_id == lc_load_upward_dylib)
            {
                kind = "upward load";
            }
            else if (command_id == lc_lazy_load_dylib)
            {
                kind = "lazy load";
            }
            inspection.dynamic_libraries.push_back({
                .path = std::move(*name),
                .kind = std::move(kind),
                .timestamp = read_u32(command_view, 12, ByteOrder::little),
                .current_version = read_u32(command_view, 16, ByteOrder::little),
                .compatibility_version = read_u32(command_view, 20, ByteOrder::little),
            });
            break;
        }
        case lc_rpath:
        case lc_load_dylinker:
        {
            constexpr auto path_header_size = 12;
            const auto absolute_offset = slice_file_offset + command_offset;
            const bool is_run_path = command_id == lc_rpath;
            if (command_size < path_header_size)
            {
                return std::unexpected(malformed(is_run_path ? "truncated run-path command"
                                                             : "truncated dynamic linker command",
                                                 absolute_offset));
            }
            auto path = command_string(command_view, read_u32(command_view, 8, ByteOrder::little),
                                       absolute_offset, is_run_path ? "run-path" : "dynamic linker",
                                       path_header_size);
            if (!path)
            {
                return std::unexpected(std::move(path.error()));
            }
            if (is_run_path)
            {
                inspection.run_paths.push_back(std::move(*path));
            }
            else
            {
                if (inspection.dynamic_linker)
                {
                    return std::unexpected(
                        malformed("duplicate dynamic linker command", absolute_offset));
                }
                inspection.dynamic_linker = std::move(*path);
            }
            break;
        }
        case lc_build_version:
        {
            if (command_size < 24)
            {
                return std::unexpected(malformed("truncated build version command",
                                                 slice_file_offset + command_offset));
            }
            const auto tool_count = read_u32(command_view, 20, ByteOrder::little);
            if (tool_count > (command_size - 24) / 8)
            {
                return std::unexpected(
                    malformed("build-version tool array exceeds its load command",
                              slice_file_offset + command_offset + 20));
            }
            inspection.build_versions.push_back({
                read_u32(command_view, 8, ByteOrder::little),
                read_u32(command_view, 12, ByteOrder::little),
                read_u32(command_view, 16, ByteOrder::little),
            });
            break;
        }
        case lc_version_min_macosx:
            if (command_size < 16)
            {
                return std::unexpected(malformed("truncated minimum macOS version command",
                                                 slice_file_offset + command_offset));
            }
            inspection.build_versions.push_back({
                1,
                read_u32(command_view, 8, ByteOrder::little),
                read_u32(command_view, 12, ByteOrder::little),
            });
            break;
        case lc_main:
            if (command_size < 24)
            {
                return std::unexpected(
                    malformed("truncated entry-point command", slice_file_offset + command_offset));
            }
            if (inspection.has_main_entry_point)
            {
                return std::unexpected(
                    malformed("duplicate LC_MAIN command", slice_file_offset + command_offset));
            }
            inspection.has_main_entry_point = true;
            inspection.main_entry_point = read_u64(command_view, 8, ByteOrder::little);
            inspection.main_stack_size = read_u64(command_view, 16, ByteOrder::little);
            break;
        case lc_unixthread:
            inspection.has_thread_entry = true;
            break;
        case lc_routines:
        case lc_routines_64:
            inspection.has_legacy_initializer = true;
            break;
        case lc_uuid:
            if (command_size < 24)
            {
                return std::unexpected(
                    malformed("truncated UUID command", slice_file_offset + command_offset));
            }
            if (!inspection.uuid)
            {
                std::ranges::copy(command_view.subspan(8, 16), inspection.uuid.emplace().begin());
            }
            break;
        case lc_code_signature:
            if (command_size < 16)
            {
                return std::unexpected(malformed("truncated code-signature command",
                                                 slice_file_offset + command_offset));
            }
            inspection.code_signature = {
                read_u32(command_view, 8, ByteOrder::little),
                read_u32(command_view, 12, ByteOrder::little),
            };
            if (!byte_range_fits(slice.size(), inspection.code_signature.file_offset,
                                 inspection.code_signature.size))
            {
                return std::unexpected(malformed("code-signature blob exceeds slice bounds",
                                                 slice_file_offset + command_offset + 8));
            }
            inspection.has_code_signature = true;
            break;
        case lc_dyld_exports_trie:
        case lc_dyld_chained_fixups:
        {
            const auto absolute_offset = slice_file_offset + command_offset;
            if (command_size < 16)
            {
                return std::unexpected(
                    malformed("truncated dyld link-edit command", absolute_offset));
            }
            const LinkEditData data{
                read_u32(command_view, 8, ByteOrder::little),
                read_u32(command_view, 12, ByteOrder::little),
            };
            if (!byte_range_fits(slice.size(), data.file_offset, data.size))
            {
                return std::unexpected(
                    malformed("dyld link-edit data exceeds slice bounds", absolute_offset + 8));
            }
            auto& destination = command_id == lc_dyld_exports_trie ? inspection.exports_trie
                                                                   : inspection.chained_fixups;
            if (destination)
            {
                return std::unexpected(
                    malformed("duplicate dyld link-edit command", absolute_offset));
            }
            destination = data;
            break;
        }
        case lc_dyld_info:
        case lc_dyld_info_only:
        {
            const auto absolute_offset = slice_file_offset + command_offset;
            if (command_size < 48)
            {
                return std::unexpected(malformed("truncated dyld-info command", absolute_offset));
            }
            if (inspection.dyld_info)
            {
                return std::unexpected(malformed("duplicate dyld-info command", absolute_offset));
            }
            DyldInfo info{};
            const std::array tables{&info.rebase, &info.bind, &info.weak_bind, &info.lazy_bind,
                                    &info.exports};
            for (usize index = 0; index < tables.size(); ++index)
            {
                const auto field = 8 + index * 8;
                *tables[index] = {read_u32(command_view, field, ByteOrder::little),
                                  read_u32(command_view, field + 4, ByteOrder::little)};
                if (tables[index]->size != 0 &&
                    !byte_range_fits(slice.size(), tables[index]->file_offset, tables[index]->size))
                {
                    return std::unexpected(
                        malformed("dyld-info table exceeds slice bounds", absolute_offset + field));
                }
            }
            inspection.dyld_info = info;
            break;
        }
        default:
            if ((command_id & 0x80000000) != 0)
            {
                inspection.unknown_required_commands.push_back(command_id);
            }
            break;
        }
        command_offset += command_size;
    }
    if (command_offset != command_end)
    {
        return std::unexpected(malformed("load commands do not fill the declared command region",
                                         slice_file_offset + command_offset));
    }
    if (inspection.dyld_info && inspection.dyld_info->exports.size != 0)
    {
        if (inspection.exports_trie)
        {
            return std::unexpected(malformed(
                "image has both LC_DYLD_EXPORTS_TRIE and dyld-info exports", slice_file_offset));
        }
        inspection.exports_trie = inspection.dyld_info->exports;
    }

    if (symbol_table)
    {
        auto result = parse_symbols(slice, slice_file_offset, *symbol_table, options, inspection);
        if (!result)
        {
            return std::unexpected(result.error());
        }
        if (validated_symbols)
        {
            *validated_symbols = *symbol_table;
            validated_symbols->groups = groups.value_or(detail::SymbolGroups{});
        }
    }
    return inspection;
}

std::unexpected<ParseError> file_error(std::string_view operation)
{
    const std::error_code error(errno, std::generic_category());
    return failure(ErrorCode::io, 0, std::string(operation) + ": " + error.message());
}

auto open_file(const std::filesystem::path& path, int flags)
    -> std::expected<detail::FileDescriptor, std::error_code>
{
    int fd;
    do
    {
        fd = ::open(path.c_str(), flags | O_CLOEXEC);
    } while (fd < 0 && errno == EINTR);
    if (fd < 0)
    {
        return std::unexpected(std::error_code(errno, std::generic_category()));
    }
    return detail::FileDescriptor(fd);
}

auto open_regular_file(const detail::FileDescriptor& file, const detail::FileDescriptor* discovered)
    -> std::expected<detail::FileDescriptor, ParseError>
{
    struct stat properties{};
    if (::fstat(file.get(), &properties) < 0)
    {
        return file_error("cannot check Mach-O source type");
    }
    if (!S_ISREG(properties.st_mode))
    {
        return failure(ErrorCode::io, 0, "Mach-O source is not a regular file");
    }
    if (discovered)
    {
        struct stat original{};
        if (::fstat(discovered->get(), &original) < 0)
        {
            return file_error("cannot check discovered Mach-O source identity");
        }
        if (properties.st_dev != original.st_dev || properties.st_ino != original.st_ino)
        {
            return failure(ErrorCode::io, 0,
                           "resolved Mach-O source does not match its directory authority");
        }
    }
    // Reopen the validated inode, without another lookup of the input pathname.
    auto readable = open_file(detail::descriptor_path(file), O_RDONLY | O_NONBLOCK);
    if (!readable)
    {
        return failure(ErrorCode::io, 0,
                       "cannot reopen regular file through /proc/thread-self/fd: " +
                           readable.error().message());
    }
    return std::move(*readable);
}

auto open_canonical(int directory, const std::filesystem::path& path, u64 flags, u64 resolve)
    -> std::expected<detail::FileDescriptor, ParseError>
{
    const open_how how{.flags = flags, .mode = 0, .resolve = resolve | RESOLVE_NO_SYMLINKS};
    long fd;
    do
    {
        fd = ::syscall(SYS_openat2, directory, path.c_str(), &how, sizeof(how));
    } while (fd < 0 && errno == EINTR);
    if (fd < 0)
    {
        if (errno == ENOSYS || errno == EPERM)
        {
            return file_error(
                "confined Mach-O reads require openat2 (Linux 5.6+ and host permission)");
        }
        return file_error("cannot open canonical path within its authority");
    }
    return detail::FileDescriptor(static_cast<int>(fd));
}

} // namespace

detail::FileDescriptor::~FileDescriptor()
{
    if (fd_ >= 0)
    {
        ::close(fd_);
    }
}

detail::FileDescriptor::FileDescriptor(FileDescriptor&& other) noexcept
    : fd_(std::exchange(other.fd_, -1))
{
}

auto detail::FileDescriptor::operator=(FileDescriptor&& other) noexcept -> FileDescriptor&
{
    std::swap(fd_, other.fd_);
    return *this;
}

auto detail::open_source_directory(const std::filesystem::path& canonical_path)
    -> std::expected<FileDescriptor, ParseError>
{
    return open_canonical(AT_FDCWD, canonical_path, O_PATH | O_DIRECTORY | O_CLOEXEC, 0);
}

auto detail::open_file_metadata(const std::filesystem::path& path)
    -> std::expected<FileDescriptor, std::error_code>
{
    return open_file(path, O_PATH);
}

auto detail::descriptor_path(const FileDescriptor& file) -> std::filesystem::path
{
    return std::filesystem::path("/proc/thread-self/fd") / std::to_string(file.get());
}

auto detail::open_image_file(const FileDescriptor& directory,
                             const std::filesystem::path& canonical_relative_path,
                             const FileDescriptor* discovered)
    -> std::expected<FileDescriptor, ParseError>
{
    auto file = open_canonical(directory.get(), canonical_relative_path, O_PATH | O_CLOEXEC,
                               RESOLVE_BENEATH);
    if (!file)
    {
        return std::unexpected(std::move(file.error()));
    }
    return open_regular_file(*file, discovered);
}

namespace
{
bool read_exact(const detail::FileDescriptor& file, u64 offset, std::span<std::byte> pending)
{
    while (!pending.empty())
    {
        const auto count =
            ::pread(file.get(), pending.data(), pending.size(), static_cast<off_t>(offset));
        if (count < 0 && errno == EINTR)
        {
            continue;
        }
        if (count <= 0)
        {
            return false;
        }
        offset += static_cast<u64>(count);
        pending = pending.subspan(static_cast<usize>(count));
    }
    return true;
}

} // namespace

auto detail::read_image_source(const FileDescriptor& file, Options options,
                               std::optional<u64> graph_slice_budget, SourceDigest* digest,
                               std::optional<u64> expected_slice_size)
    -> std::expected<ImageSource, ParseError>
{
    struct stat properties{};
    if (::fstat(file.get(), &properties) < 0)
    {
        return file_error("cannot determine file size");
    }
    if (!S_ISREG(properties.st_mode) || properties.st_size < 0)
    {
        return failure(ErrorCode::io, 0, "Mach-O source is not a regular file");
    }
    const auto file_size = static_cast<u64>(properties.st_size);
    if (options.maximum_file_bytes && file_size > *options.maximum_file_bytes)
    {
        return failure(ErrorCode::io, 0, "file exceeds the inspection size limit");
    }
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash(
        digest ? EVP_MD_CTX_new() : nullptr, EVP_MD_CTX_free);
    if (digest && (!hash || EVP_DigestInit_ex(hash.get(), EVP_sha256(), nullptr) != 1 ||
                   EVP_DigestUpdate(hash.get(), &file_size, sizeof(file_size)) != 1))
    {
        return failure(ErrorCode::io, 0, "cannot fingerprint Mach-O source");
    }
    const auto read_at = [&](u64 offset, std::span<std::byte> destination)
    {
        return read_exact(file, offset, destination) &&
               (!hash || EVP_DigestUpdate(hash.get(), destination.data(), destination.size()) == 1);
    };
    auto selected = select_slice(file_size, read_at,
                                 graph_slice_budget ? max_graph_architectures
                                                    : std::numeric_limits<u32>::max());
    if (!selected)
    {
        return std::unexpected(std::move(selected.error()));
    }
    const auto& info = selected->info();
    if (expected_slice_size && info.size != *expected_slice_size)
    {
        return failure(ErrorCode::io, info.offset,
                       "Mach-O source changed since dependency discovery");
    }
    if (graph_slice_budget && info.size > *graph_slice_budget)
    {
        return failure(ErrorCode::io, info.offset,
                       "selected Mach-O slice exceeds the graph source size limit");
    }
    if (info.size > static_cast<u64>(std::numeric_limits<ssize_t>::max()))
    {
        return failure(ErrorCode::io, info.offset,
                       "selected slice is too large to inspect in this process");
    }
    SourceBytes slice(static_cast<usize>(info.size));
    if (!read_at(info.offset, slice.writable()))
    {
        return short_read(info.offset);
    }
    // Foreign slice extents were checked against this length, even if their payloads were skipped.
    if (::fstat(file.get(), &properties) < 0)
    {
        return file_error("cannot recheck file size");
    }
    if (static_cast<u64>(properties.st_size) != file_size)
    {
        return failure(ErrorCode::io, 0, "file size changed while reading Mach-O slices");
    }
    if (hash && EVP_DigestFinal_ex(hash.get(), digest->data(), nullptr) != 1)
    {
        return failure(ErrorCode::io, info.offset, "cannot fingerprint Mach-O source");
    }
    SymbolTable symbols{};
    auto inspection = parse_thin(slice.view(), std::move(*selected), options, &symbols);
    if (!inspection)
    {
        return std::unexpected(std::move(inspection.error()));
    }
    return ImageSource{std::move(slice), std::move(*inspection), symbols};
}

auto detail::fingerprint_range(Bytes bytes, u64 offset) -> std::expected<SourceDigest, ParseError>
{
    SourceDigest digest;
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> hash(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    if (!hash || EVP_DigestInit_ex(hash.get(), EVP_sha256(), nullptr) != 1 ||
        EVP_DigestUpdate(hash.get(), bytes.data(), bytes.size()) != 1 ||
        EVP_DigestFinal_ex(hash.get(), digest.data(), nullptr) != 1)
    {
        return failure(ErrorCode::io, offset, "cannot fingerprint legacy table");
    }
    return digest;
}

auto detail::read_verified_range(const FileDescriptor& file, u64 offset,
                                 std::span<std::byte> destination, const SourceDigest& expected,
                                 usize verified_prefix) -> std::expected<void, ParseError>
{
    if (!read_exact(file, offset + verified_prefix, destination.subspan(verified_prefix)))
    {
        return short_read(offset);
    }
    auto actual = fingerprint_range(destination, offset);
    if (!actual)
    {
        return std::unexpected(std::move(actual.error()));
    }
    if (*actual != expected)
    {
        return failure(ErrorCode::io, offset, "legacy table changed since staging");
    }
    return {};
}

auto inspect_bytes(const std::vector<std::byte>& bytes, Options options)
    -> std::expected<Inspection, ParseError>
{
    const Bytes file(bytes);
    const auto read_at = [&](u64 offset, std::span<std::byte> destination)
    {
        std::ranges::copy(file.subspan(offset, destination.size()), destination.begin());
        return true;
    };
    auto selected = select_slice(file.size(), read_at, std::numeric_limits<u32>::max());
    if (!selected)
    {
        return std::unexpected(std::move(selected.error()));
    }

    const auto slice = file.subspan(selected->info().offset, selected->info().size);
    return parse_thin(slice, std::move(*selected), options);
}

namespace
{
auto read_regular_source(const std::filesystem::path& path, Options options)
    -> std::expected<detail::ImageSource, ParseError>
{
    auto metadata = detail::open_file_metadata(path);
    if (!metadata)
    {
        return failure(ErrorCode::io, 0, "cannot open file: " + metadata.error().message());
    }
    auto file = open_regular_file(*metadata, nullptr);
    if (!file)
    {
        return std::unexpected(std::move(file.error()));
    }
    return detail::read_image_source(*file, options);
}
} // namespace

auto inspect_file(const std::filesystem::path& path, Options options)
    -> std::expected<Inspection, ParseError>
{
    auto source = read_regular_source(path, options);
    if (!source)
    {
        return std::unexpected(std::move(source.error()));
    }
    return std::move(source->inspection);
}

InspectionSnapshot::InspectionSnapshot(std::unique_ptr<const detail::ImageSource> source)
    : source_(std::move(source))
{
}

InspectionSnapshot::~InspectionSnapshot() = default;
InspectionSnapshot::InspectionSnapshot(InspectionSnapshot&&) noexcept = default;
InspectionSnapshot& InspectionSnapshot::operator=(InspectionSnapshot&&) noexcept = default;

auto InspectionSnapshot::read(const std::filesystem::path& path, Options options)
    -> std::expected<InspectionSnapshot, ParseError>
{
    auto source = read_regular_source(path, options);
    if (!source)
    {
        return std::unexpected(std::move(source.error()));
    }
    return InspectionSnapshot(std::make_unique<detail::ImageSource>(std::move(*source)));
}

const Inspection& InspectionSnapshot::header() const
{
    return source_->inspection;
}

} // namespace logic_compat::macho
