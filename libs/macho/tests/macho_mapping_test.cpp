// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/mapping.hpp>

#include <logic_compat/macho/binding.hpp>
#include <logic_compat/macho/fixups.hpp>

#include "../macho_binding_internal.hpp"
#include "../macho_dependencies_internal.hpp"
#include "../macho_file_internal.hpp"
#include "../macho_image_queries_internal.hpp"
#include "../macho_objc_imports_internal.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{

using logic_compat::macho::ErrorCode;
using logic_compat::macho::map_image;

constexpr std::uint64_t image_base = 0x1'0000'0000;
constexpr std::size_t page = 4096;
constexpr std::size_t segment_size = 72;
constexpr std::size_t pagezero = 32;
constexpr std::size_t text = pagezero + segment_size;
constexpr std::size_t data = text + segment_size;
constexpr std::size_t text_file_offset = 513;
constexpr std::size_t data_file_offset = 521;
constexpr std::size_t fixup_payload = 768;
constexpr std::size_t starts = fixup_payload + 32;
constexpr std::size_t data_starts = starts + 20;
constexpr std::size_t first_fixup = data_file_offset + 4;
constexpr std::size_t second_fixup = data_file_offset + 16;
constexpr std::size_t linkedit = data + segment_size;
constexpr std::size_t fixups_command = linkedit + segment_size;
constexpr std::size_t first_library = fixups_command + 16;
constexpr std::size_t dylib_command_size = 32;

thread_local int calls_before_failure = -1;
thread_local void* failed_address = nullptr;
thread_local std::array<std::uintptr_t, 16>* tracked_pages = nullptr;
thread_local std::size_t tracked_count = 0;

void put_le(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value,
            std::size_t width = 4)
{
    for (std::size_t index = 0; index < width; ++index)
    {
        bytes[offset + index] = static_cast<std::byte>(value >> (8 * index));
    }
}

std::vector<std::byte> image_bytes()
{
    std::vector<std::byte> bytes(1024);
    put_le(bytes, 0, 0xfeedfacf);
    put_le(bytes, 4, 0x01000007);
    put_le(bytes, 8, 3);
    put_le(bytes, 12, 2);
    put_le(bytes, 16, 3);
    put_le(bytes, 20, 3 * segment_size);
    const auto segment = [&](std::size_t offset, std::string_view name, std::uint64_t address,
                             std::uint64_t size, std::uint64_t file_offset, std::uint64_t file_size,
                             unsigned protection)
    {
        put_le(bytes, offset, 0x19);
        put_le(bytes, offset + 4, segment_size);
        for (std::size_t index = 0; index < name.size(); ++index)
        {
            bytes[offset + 8 + index] = static_cast<std::byte>(name[index]);
        }
        put_le(bytes, offset + 24, address, 8);
        put_le(bytes, offset + 32, size, 8);
        put_le(bytes, offset + 40, file_offset, 8);
        put_le(bytes, offset + 48, file_size, 8);
        put_le(bytes, offset + 56, protection);
        put_le(bytes, offset + 60, protection);
    };
    segment(pagezero, "__PAGEZERO", 0, image_base, 0, 0, 0);
    segment(text, "__TEXT", image_base, 16, text_file_offset, 3, 5);
    segment(data, "__DATA", image_base + 3 * page, page + 1, data_file_offset, 1, 3);
    bytes[text_file_offset] = std::byte{0x11};
    bytes[text_file_offset + 2] = std::byte{0x33};
    bytes[text_file_offset + 3] = std::byte{0xff};
    bytes[data_file_offset] = std::byte{0x44};
    bytes[data_file_offset + 1] = std::byte{0xff};
    return bytes;
}

void put_be(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value,
            std::size_t width = 4)
{
    for (std::size_t index = 0; index < width; ++index)
    {
        bytes[offset + width - 1 - index] = static_cast<std::byte>(value >> (8 * index));
    }
}

std::vector<std::byte> universal_image()
{
    const auto thin = image_bytes();
    std::vector<std::byte> bytes(page + thin.size());
    put_be(bytes, 0, 0xcafebabe);
    put_be(bytes, 4, 1);
    put_be(bytes, 8, 0x01000007);
    put_be(bytes, 12, 3);
    put_be(bytes, 16, page);
    put_be(bytes, 20, thin.size());
    put_be(bytes, 24, 12);
    std::ranges::copy(thin, bytes.begin() + page);
    return bytes;
}

std::vector<std::byte> chained_image(unsigned format, unsigned chain_page_size)
{
    auto bytes = image_bytes();
    put_le(bytes, 16, 5);
    put_le(bytes, 20, 4 * segment_size + 16);
    put_le(bytes, text + 32, page, 8);
    put_le(bytes, text + 40, 0, 8);
    put_le(bytes, text + 48, 400, 8);
    put_le(bytes, data + 48, 40, 8);
    put_le(bytes, linkedit, 0x19);
    put_le(bytes, linkedit + 4, segment_size);
    constexpr std::string_view name = "__LINKEDIT";
    for (std::size_t index = 0; index < name.size(); ++index)
    {
        bytes[linkedit + 8 + index] = static_cast<std::byte>(name[index]);
    }
    put_le(bytes, linkedit + 24, image_base + 5 * page, 8);
    put_le(bytes, linkedit + 32, page, 8);
    put_le(bytes, linkedit + 40, fixup_payload, 8);
    put_le(bytes, linkedit + 48, 80, 8);
    put_le(bytes, linkedit + 56, 1);
    put_le(bytes, linkedit + 60, 1);
    put_le(bytes, fixups_command, 0x80000034);
    put_le(bytes, fixups_command + 4, 16);
    put_le(bytes, fixups_command + 8, fixup_payload);
    put_le(bytes, fixups_command + 12, 80);

    put_le(bytes, fixup_payload + 4, 32);
    put_le(bytes, fixup_payload + 8, 80);
    put_le(bytes, fixup_payload + 12, 80);
    put_le(bytes, fixup_payload + 20, 1);
    put_le(bytes, starts, 4);
    put_le(bytes, starts + 12, 20);
    const unsigned page_count = chain_page_size == page ? 2 : 1;
    put_le(bytes, data_starts, 22 + 2 * page_count);
    put_le(bytes, data_starts + 4, chain_page_size, 2);
    put_le(bytes, data_starts + 6, format, 2);
    put_le(bytes, data_starts + 8, 3 * page, 8);
    put_le(bytes, data_starts + 20, page_count, 2);
    put_le(bytes, data_starts + 22, 4, 2);
    put_le(bytes, data_starts + 24, 0xffff, 2);
    const auto address_prefix = format == 2 ? image_base : 0;
    put_le(bytes, first_fixup, (address_prefix + 0x100) | (std::uint64_t{3} << 51), 8);
    put_le(bytes, second_fixup, address_prefix + 4 * page, 8);
    return bytes;
}

std::vector<std::byte> binding_image(unsigned format)
{
    auto bytes = chained_image(6, 4096);
    put_le(bytes, 16, 8);
    put_le(bytes, 20, 4 * segment_size + 16 + 3 * dylib_command_size);
    put_le(bytes, text + 48, 480, 8);
    for (unsigned index = 0; index < 3; ++index)
    {
        const auto command = first_library + index * dylib_command_size;
        put_le(bytes, command, index == 0 ? 0x0d : 0x0c);
        put_le(bytes, command + 4, dylib_command_size);
        put_le(bytes, command + 8, 24);
        bytes[command + 24] = static_cast<std::byte>('a' + index);
    }
    constexpr unsigned imports_offset = 80;
    const unsigned entry_size = format == 1 ? 4 : (format == 2 ? 8 : 16);
    const auto symbols_offset = imports_offset + 2 * entry_size;
    constexpr std::string_view names{"_first\0_second\0", 15};
    put_le(bytes, linkedit + 48, symbols_offset + names.size(), 8);
    put_le(bytes, fixups_command + 12, symbols_offset + names.size());
    put_le(bytes, fixup_payload + 12, symbols_offset);
    put_le(bytes, fixup_payload + 16, 2);
    put_le(bytes, fixup_payload + 20, format);
    const auto first_import = fixup_payload + imports_offset;
    const auto second_import = first_import + entry_size;
    if (format == 3)
    {
        put_le(bytes, first_import, 2, 8);
        put_le(bytes, first_import + 8, std::uint64_t{1} << 34, 8);
        put_le(bytes, second_import, 0xfffe | (std::uint64_t{1} << 16) | (std::uint64_t{7} << 32),
               8);
        put_le(bytes, second_import + 8, static_cast<std::uint64_t>(-12345678901LL), 8);
    }
    else
    {
        put_le(bytes, first_import, 2);
        put_le(bytes, second_import, 0xfe | (1U << 8) | (7U << 9));
        if (format == 2)
        {
            put_le(bytes, first_import + 4, 257);
            put_le(bytes, second_import + 4, static_cast<std::uint32_t>(-99));
        }
    }
    for (std::size_t index = 0; index < names.size(); ++index)
    {
        bytes[fixup_payload + symbols_offset + index] = static_cast<std::byte>(names[index]);
    }
    put_le(bytes, first_fixup,
           (std::uint64_t{1} << 63) | (std::uint64_t{255} << 24) | (std::uint64_t{3} << 51), 8);
    put_le(bytes, second_fixup, (std::uint64_t{1} << 63) | (std::uint64_t{7} << 24) | 1, 8);
    return bytes;
}

std::vector<std::byte> single_dependency_consumer()
{
    auto bytes = binding_image(2);
    put_le(bytes, 12, 6);
    put_le(bytes, 16, 7);
    put_le(bytes, 20, 4 * segment_size + 16 + 2 * dylib_command_size);
    put_le(bytes, fixup_payload + 80, 1);
    put_le(bytes, fixup_payload + 88, 1 | (1U << 8) | (7U << 9));
    put_le(bytes, fixup_payload + 92, 0);
    put_le(bytes, second_fixup, (std::uint64_t{1} << 63) | 1, 8);
    put_le(bytes, data + 60, 1);
    return bytes;
}

std::vector<std::byte> binding_provider(bool has_weak_symbol)
{
    auto bytes = single_dependency_consumer();
    bytes[first_library + 24] = std::byte{'b'};
    put_le(bytes, fixup_payload + 12, 80);
    put_le(bytes, fixup_payload + 16, 0);
    put_le(bytes, starts + 12, 0);
    put_le(bytes, linkedit + 48, 256, 8);
    constexpr std::size_t export_command = first_library + dylib_command_size;
    constexpr std::size_t export_payload = fixup_payload + 160;
    const std::vector<unsigned char> trie =
        has_weak_symbol
            ? std::vector<unsigned char>{0,   2,    '_',  'f', 'i', 'r', 's',  't',  0,  19,
                                         '_', 's',  'e',  'c', 'o', 'n', 'd',  0,    24, 3,
                                         0,   0xa0, 0x60, 0,   3,   0,   0xc0, 0x60, 0}
            : std::vector<unsigned char>{0, 1,  '_', 'f', 'i',  'r',  's', 't',
                                         0, 10, 3,   0,   0xa0, 0x60, 0};
    put_le(bytes, export_command, 0x80000033);
    put_le(bytes, export_command + 8, export_payload);
    put_le(bytes, export_command + 12, trie.size());
    for (std::size_t index = 0; index < trie.size(); ++index)
    {
        bytes[export_payload + index] = static_cast<std::byte>(trie[index]);
    }
    return bytes;
}

std::uintptr_t pointer_at(const std::byte* location)
{
    std::uintptr_t pointer = 0;
    std::memcpy(&pointer, location, sizeof(pointer));
    return pointer;
}

TEST(MachOImageQueries, ChargesAllIndexCapacitiesAndValidatesSectionExtents)
{
    using namespace logic_compat;
    auto bytes = binding_provider(false);
    constexpr u32 record = fixup_payload + 208;
    constexpr u32 strings = record + 16;
    put_le(bytes, record, 1);
    put_le(bytes, record + 4, 0x0f, 1);
    put_le(bytes, record + 5, 1, 1);
    put_le(bytes, record + 8, image_base + 3 * page, 8);
    std::memcpy(bytes.data() + strings, "\0_name", 7);
    const auto mapping = map_image(bytes);
    ASSERT_TRUE(mapping) << mapping.error().message;
    auto inspection = macho::inspect_bytes(bytes);
    ASSERT_TRUE(inspection);
    auto& segment = inspection->segments[2];
    ASSERT_EQ(segment.name, "__DATA");
    macho::Section section{};
    section.name = "__marker";
    section.segment_name = segment.name;
    section.address = segment.virtual_address;
    section.size = segment.file_size;
    section.file_offset = segment.file_offset;
    section.has_file_contents = true;
    segment.sections.push_back(section);
    section.name = "__bad_offset";
    ++section.file_offset;
    segment.sections.push_back(section);
    section.name = "__bad_owner";
    section.segment_name = "__TEXT";
    segment.sections.push_back(section);
    section.name = "__too_big";
    section.segment_name = segment.name;
    section.has_file_contents = false;
    section.size = segment.virtual_size + 1;
    segment.sections.push_back(section);
    section.name = "__empty";
    section.address += segment.virtual_size;
    section.size = 0;
    segment.sections.push_back(section);
    macho::detail::ImageSource source{macho::detail::SourceBytes(bytes.size()),
                                      std::move(*inspection),
                                      {record, 1, strings, 7, {0, 0, 0, 1}}};
    std::ranges::copy(bytes, source.slice.writable().begin());
    u64 budget = 4096;
    const auto queries =
        macho::detail::prepare_image_queries(source.inspection, source, *mapping, budget);
    ASSERT_TRUE(queries);
    ASSERT_EQ(queries->named_sections.size(), 2U);
    EXPECT_EQ(queries->named_sections.front()->name, "__empty");
    EXPECT_EQ(queries->named_sections.back()->name, "__marker");
    EXPECT_EQ(queries->symbols.size(), 1U);
    const auto cost = queries->segments.capacity() * sizeof(const macho::Segment*) +
                      (queries->named_sections.capacity() + queries->symbol_sections.capacity()) *
                          sizeof(const macho::Section*) +
                      queries->symbols.capacity() * sizeof(u32);
    EXPECT_EQ(4096 - budget, cost);
    budget = cost - 1;
    const auto short_index =
        macho::detail::prepare_image_queries(source.inspection, source, *mapping, budget);
    ASSERT_FALSE(short_index);
    EXPECT_EQ(short_index.error().code, macho::ErrorCode::dependency_limit);
    EXPECT_EQ(budget, cost - 1);
    budget = cost;
    EXPECT_TRUE(macho::detail::prepare_image_queries(source.inspection, source, *mapping, budget));
    EXPECT_EQ(budget, 0U);
}

std::string permissions_at(std::uintptr_t target)
{
    std::ifstream maps("/proc/self/maps");
    for (std::string line; std::getline(maps, line);)
    {
        std::istringstream fields(line);
        std::uintptr_t first = 0;
        std::uintptr_t last = 0;
        char separator{};
        std::string permissions;
        if (fields >> std::hex >> first >> separator >> last >> permissions && separator == '-' &&
            first <= target && target < last)
        {
            return permissions;
        }
    }
    return {};
}

} // namespace

extern "C" int __real_mprotect(void* address, std::size_t size, int protection);

extern "C" int __wrap_mprotect(void* address, std::size_t size, int protection)
{
    if (tracked_pages && tracked_count < tracked_pages->size())
    {
        (*tracked_pages)[tracked_count++] = reinterpret_cast<std::uintptr_t>(address);
    }
    if (calls_before_failure == 0)
    {
        calls_before_failure = -1;
        failed_address = address;
        errno = EACCES;
        return -1;
    }
    if (calls_before_failure > 0)
    {
        --calls_before_failure;
    }
    return __real_mprotect(address, size, protection);
}

TEST(MachOMapping, CopiesSliceRelativeBytesAndAppliesProtections)
{
    ASSERT_EQ(sysconf(_SC_PAGESIZE), page);
    auto result = map_image(universal_image());
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(result->guest_base(), image_base);
    EXPECT_EQ(result->size(), 5 * page);
    auto* const base = result->host_base();
    const auto address = reinterpret_cast<std::uintptr_t>(base);
    EXPECT_EQ(permissions_at(address), "r-xp");
    EXPECT_EQ(permissions_at(address + page), "---p");
    EXPECT_EQ(permissions_at(address + 3 * page), "rw-p");
    EXPECT_EQ(base[0], std::byte{0x11});
    EXPECT_EQ(base[2], std::byte{0x33});
    EXPECT_TRUE(std::all_of(base + 3, base + page,
                            [](std::byte byte)
                            {
                                return byte == std::byte{0};
                            }));
    EXPECT_EQ(base[3 * page], std::byte{0x44});
    EXPECT_TRUE(std::all_of(base + 3 * page + 1, base + 5 * page,
                            [](std::byte byte)
                            {
                                return byte == std::byte{0};
                            }));
    base[3 * page + 1] = std::byte{0x77};
    EXPECT_EQ(base[3 * page + 1], std::byte{0x77});
}

TEST(MachOMapping, MovesOwnershipAndReleasesBothReservations)
{
    std::uintptr_t first = 0;
    std::uintptr_t second = 0;
    {
        auto left = map_image(image_bytes());
        auto right = map_image(image_bytes());
        ASSERT_TRUE(left);
        ASSERT_TRUE(right);
        first = reinterpret_cast<std::uintptr_t>(left->host_base());
        second = reinterpret_cast<std::uintptr_t>(right->host_base());
        {
            auto owner = std::move(*right);
            *left = std::move(owner);
        }
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(left->host_base()), second);
        EXPECT_EQ(permissions_at(second), "r-xp");
        EXPECT_TRUE(permissions_at(first).empty());
    }
    EXPECT_TRUE(permissions_at(second).empty());
}

TEST(MachOMapping, RollsBackAfterSecondSegmentProtectionFailure)
{
    const auto bytes = image_bytes();
    calls_before_failure = 3;
    const auto result = map_image(bytes);
    calls_before_failure = -1;
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::mapping_failed);
    EXPECT_EQ(result.error().offset, data_file_offset);
    ASSERT_NE(failed_address, nullptr);
    const auto address = reinterpret_cast<std::uintptr_t>(std::exchange(failed_address, nullptr));
    EXPECT_TRUE(permissions_at(address).empty());
    EXPECT_TRUE(permissions_at(address - 3 * page).empty());
}

TEST(MachOMapping, MapsAFileEmptySegmentAndPropagatesInvalidFileExtents)
{
    auto bytes = image_bytes();
    put_le(bytes, data + 48, 0, 8);
    const auto result = map_image(bytes);
    ASSERT_TRUE(result) << result.error().message;
    const auto* const zero_fill = result->host_base() + 3 * page;
    EXPECT_TRUE(std::all_of(zero_fill, zero_fill + 2 * page,
                            [](std::byte byte)
                            {
                                return byte == std::byte{0};
                            }));

    put_le(bytes, data + 40, bytes.size(), 8);
    put_le(bytes, data + 48, 1, 8);
    const auto invalid = map_image(bytes);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code, ErrorCode::malformed);
    EXPECT_EQ(invalid.error().offset, data + 40);
}

TEST(MachOMapping, RejectsUnsupportedLayouts)
{
    const auto rejects = [](std::size_t offset, std::uint64_t value, std::size_t width)
    {
        auto bytes = image_bytes();
        put_le(bytes, offset, value, width);
        const auto result = map_image(bytes);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, ErrorCode::unsupported_mapping);
    };
    rejects(data + 24, image_base, 8);
    rejects(data + 24, image_base + 1, 8);
    rejects(data + 24, image_base + 512 * 1024 * 1024, 8);
    rejects(data + 24, 0xffff'ffff'ffff'f000, 8);
    rejects(text + 32, 2, 8);
    rejects(text + 56, 1, 4);
    rejects(data + 56, 8, 4);
    rejects(data + 68, 1, 4);
    rejects(pagezero + 32, image_base + page, 8);
    rejects(12, 1, 4);
}

TEST(MachOMapping, RejectsOverflowFromPageRoundingAlone)
{
    auto bytes = image_bytes();
    put_le(bytes, data + 24, UINT64_MAX - (page - 1), 8);
    put_le(bytes, data + 32, page - 1, 8);
    const auto result = map_image(bytes);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::unsupported_mapping);
    EXPECT_EQ(result.error().message, "virtual extent overflows in segment __DATA");
}

TEST(MachOMapping, AppliesChainedRebasesBeforeSealingReadOnlyPages)
{
    using logic_compat::macho::MappingMode;
    for (const auto& [format, chain_page_size] : {std::pair{2U, 4096U}, std::pair{6U, 16384U}})
    {
        auto bytes = chained_image(format, chain_page_size);
        put_le(bytes, data + 60, 1);
        const auto raw = map_image(bytes);
        ASSERT_TRUE(raw) << raw.error().message;
        const auto result = map_image(bytes, MappingMode::chained_rebases);
        ASSERT_TRUE(result) << result.error().message;
        const auto* base = result->host_base();
        EXPECT_EQ(permissions_at(reinterpret_cast<std::uintptr_t>(base + 3 * page)), "r--p");
        EXPECT_EQ(pointer_at(base + 3 * page + 4), reinterpret_cast<std::uintptr_t>(base + 0x100));
        EXPECT_EQ(pointer_at(base + 3 * page + 16),
                  reinterpret_cast<std::uintptr_t>(base + 4 * page));
        EXPECT_EQ(pointer_at(raw->host_base() + 3 * page + 4),
                  ((format == 2 ? image_base : 0) + 0x100) | (std::uint64_t{3} << 51));
    }
}

TEST(MachOMapping, RejectsMalformedChainsAndUnsupportedBinding)
{
    using logic_compat::macho::MappingMode;
    const auto rejects = [](std::size_t offset, std::uint64_t value, std::size_t width,
                            ErrorCode expected = ErrorCode::malformed)
    {
        auto bytes = chained_image(6, 4096);
        put_le(bytes, offset, value, width);
        const auto result = map_image(bytes, MappingMode::chained_rebases);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, expected) << result.error().message;
    };
    rejects(fixup_payload + 4, 79, 4);
    rejects(fixup_payload + 16, 1, 4, ErrorCode::unsupported_fixups);
    rejects(starts, 5, 4);
    rejects(starts + 12, 4, 4);
    rejects(data_starts, 0xffffffff, 4);
    rejects(data_starts + 6, 1, 2, ErrorCode::unsupported_fixups);
    rejects(data_starts + 8, 2 * page, 8);
    rejects(data_starts + 22, 4092, 2);
    rejects(data_starts + 22, 36, 2);
    rejects(data_starts + 22, 0x8001, 2);
    rejects(first_fixup, 0x100 | (std::uint64_t{0xfff} << 51), 8);
    rejects(first_fixup, 0x100 | (std::uint64_t{1} << 51), 8);
    rejects(first_fixup, std::uint64_t{1} << 44, 8);
    rejects(first_fixup, 2 * page, 8);
    rejects(second_fixup, std::uint64_t{1} << 63, 8, ErrorCode::unsupported_fixups);
}

TEST(MachOMapping, PreservesHighByteOfChainedRebasesAndBoundsTheirUntaggedTargets)
{
    using logic_compat::macho::MappingMode;
    constexpr std::uint64_t high8 = 0x80;
    for (const unsigned format : {2U, 6U})
    {
        SCOPED_TRACE(format);
        auto bytes = chained_image(format, page);
        const auto untagged = (format == 2 ? image_base : 0) + 0x100;
        put_le(bytes, first_fixup, untagged | (high8 << 36) | (std::uint64_t{3} << 51), 8);
        const auto fixups = logic_compat::macho::inspect_fixups(bytes);
        ASSERT_TRUE(fixups) << fixups.error().message;
        ASSERT_EQ(fixups->rebases.size(), 2U);
        EXPECT_EQ(fixups->rebases[0].target, 0x100U);
        EXPECT_EQ(fixups->rebases[0].high8, high8);
        EXPECT_EQ(fixups->rebases[1].high8, 0U);
        const auto mapped = map_image(bytes, MappingMode::chained_rebases);
        ASSERT_TRUE(mapped) << mapped.error().message;
        const auto* base = mapped->host_base();
        EXPECT_EQ(pointer_at(base + 3 * page + 4),
                  reinterpret_cast<std::uintptr_t>(base + 0x100) + (high8 << 56));
        EXPECT_EQ(pointer_at(base + 3 * page + 16),
                  reinterpret_cast<std::uintptr_t>(base + 4 * page));

        const auto gap = (format == 2 ? image_base : 0) + 2 * page;
        put_le(bytes, first_fixup, gap | (high8 << 36), 8);
        const auto outside = map_image(bytes, MappingMode::chained_rebases);
        ASSERT_FALSE(outside);
        EXPECT_EQ(outside.error().code, ErrorCode::malformed);
        EXPECT_EQ(outside.error().offset, first_fixup);
    }
}

TEST(MachOFixups, DecodesThreeImportFormatsAndTwoBindSlots)
{
    using logic_compat::macho::inspect_chained_fixups;
    constexpr std::int64_t expected_addends[][2]{{0, 0}, {257, -99}, {1LL << 34, -12345678901LL}};
    for (unsigned format = 1; format <= 3; ++format)
    {
        const auto bytes = binding_image(format);
        const auto fixups = inspect_chained_fixups(bytes);
        ASSERT_TRUE(fixups) << fixups.error().message;
        ASSERT_EQ(fixups->imports.size(), 2);
        EXPECT_EQ(fixups->imports[0].symbol, "_first");
        EXPECT_EQ(fixups->imports[0].library_ordinal, 2);
        EXPECT_FALSE(fixups->imports[0].weak_import);
        EXPECT_EQ(fixups->imports[0].addend, expected_addends[format - 1][0]);
        EXPECT_EQ(fixups->imports[1].symbol, "_second");
        EXPECT_EQ(fixups->imports[1].library_ordinal, -2);
        EXPECT_TRUE(fixups->imports[1].weak_import);
        EXPECT_EQ(fixups->imports[1].addend, expected_addends[format - 1][1]);
        ASSERT_EQ(fixups->binds.size(), 2);
        EXPECT_EQ(fixups->binds[0].location, 3 * page + 4);
        EXPECT_EQ(fixups->binds[0].import_index, 0);
        EXPECT_EQ(fixups->binds[0].inline_addend, 255);
        EXPECT_EQ(fixups->binds[1].location, 3 * page + 16);
        EXPECT_EQ(fixups->binds[1].import_index, 1);
        EXPECT_EQ(fixups->binds[1].inline_addend, 7);
        EXPECT_TRUE(fixups->rebases.empty());
    }
}

TEST(MachOFixups, DecodesWeakLookupOrdinalInThreeImportFormats)
{
    using logic_compat::macho::inspect_chained_fixups;
    constexpr std::int64_t expected_addends[][2]{{0, 0}, {257, -99}, {1LL << 34, -12345678901LL}};
    for (unsigned format = 1; format <= 3; ++format)
    {
        SCOPED_TRACE(format);
        auto bytes = binding_image(format);
        const auto first_import = fixup_payload + 80;
        const auto second_import = first_import + (format == 1 ? 4 : (format == 2 ? 8 : 16));
        // The ordinal is the low byte of a narrow import and the low 16 bits of a wide one.
        put_le(bytes, first_import, 0xfd, 1);
        put_le(bytes, second_import, 0xfd, 1);
        if (format == 3)
        {
            put_le(bytes, first_import + 1, 0xff, 1);
        }
        const auto fixups = inspect_chained_fixups(bytes);
        ASSERT_TRUE(fixups) << fixups.error().message;
        ASSERT_EQ(fixups->imports.size(), 2);
        ASSERT_EQ(fixups->binds.size(), 2);
        for (std::size_t index = 0; index < 2; ++index)
        {
            const auto& import = fixups->imports[index];
            EXPECT_EQ(import.symbol, index == 0 ? "_first" : "_second");
            EXPECT_EQ(import.library_ordinal, -3);
            EXPECT_EQ(import.weak_import, index == 1);
            EXPECT_FALSE(import.coalesced);
            EXPECT_EQ(import.addend, expected_addends[format - 1][index]);
            EXPECT_EQ(fixups->binds[index].import_index, index);
        }
        const auto generic = logic_compat::macho::inspect_fixups(bytes);
        ASSERT_TRUE(generic) << generic.error().message;
        EXPECT_EQ(generic->imports[0].library_ordinal, -3);
    }
}

TEST(MachOFixups, BoundsSpecialOrdinalsByImportFormatWidth)
{
    using logic_compat::macho::inspect_chained_fixups;
    const auto ordinal =
        [](unsigned format,
           std::uint64_t encoded) -> std::expected<std::int32_t, logic_compat::macho::ParseError>
    {
        auto bytes = binding_image(format);
        put_le(bytes, fixup_payload + 80, encoded, format == 3 ? 2 : 1);
        return inspect_chained_fixups(bytes).transform(
            [](const auto& fixups)
            {
                return fixups.imports[0].library_ordinal;
            });
    };
    const auto rejected = [&](unsigned format, std::uint64_t encoded)
    {
        const auto result = ordinal(format, encoded);
        return !result && result.error().code == ErrorCode::malformed &&
               result.error().offset == fixup_payload + 80;
    };
    for (const unsigned format : {1U, 2U})
    {
        SCOPED_TRACE(format);
        EXPECT_EQ(ordinal(format, 0xfd), -3);
        EXPECT_EQ(ordinal(format, 0xff), -1);
        EXPECT_EQ(ordinal(format, 0), 0);
        EXPECT_TRUE(rejected(format, 0xfc)); // -4 names no lookup
        EXPECT_TRUE(rejected(format, 0xf1)); // the lowest reserved value, -15
        EXPECT_TRUE(rejected(format, 0xf0)); // regular ordinal 240 of two dependencies
    }
    EXPECT_EQ(ordinal(3, 0xfffd), -3);
    EXPECT_EQ(ordinal(3, 0xffff), -1);
    EXPECT_TRUE(rejected(3, 0xfffc));
    EXPECT_TRUE(rejected(3, 0xfff1));
    EXPECT_TRUE(rejected(3, 0x00fd)); // not sign-extended from eight bits: ordinal 253
}

TEST(MachOFixups, RejectsMalformedImportTablesAndBindSlots)
{
    using logic_compat::macho::inspect_chained_fixups;
    const auto rejects = [](std::size_t offset, std::uint64_t value, std::size_t width)
    {
        auto bytes = binding_image(3);
        put_le(bytes, offset, value, width);
        const auto fixups = inspect_chained_fixups(bytes);
        ASSERT_FALSE(fixups);
        EXPECT_EQ(fixups.error().code, ErrorCode::malformed) << fixups.error().message;
    };
    constexpr auto first_import = fixup_payload + 80;
    rejects(fixup_payload + 16, 3, 4);
    rejects(first_import, 3, 8);
    rejects(first_import, 0xfffc, 8);
    rejects(first_import, 2 | (1U << 17), 8);
    rejects(first_import, 2 | (std::uint64_t{15} << 32), 8);
    rejects(fixup_payload + 112 + 14, 'x', 1);
    rejects(second_fixup, (std::uint64_t{1} << 63) | 2, 8);
    rejects(second_fixup, (std::uint64_t{1} << 63) | (std::uint64_t{1} << 32), 8);
}

TEST(MachOBinding, WritesBothAddendsAndKeepsProviderAlive)
{
    using logic_compat::macho::bind_image;
    using logic_compat::macho::map_provider;
    auto provider = map_provider(binding_provider(true));
    ASSERT_TRUE(provider) << provider.error().message;
    const auto image = bind_image(single_dependency_consumer(), std::move(*provider));
    ASSERT_TRUE(image) << image.error().message;
    const auto* consumer_base = image->consumer().host_base();
    const auto* provider_base = image->provider().host_base();
    EXPECT_EQ(pointer_at(consumer_base + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(provider_base + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(consumer_base + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(provider_base + 3 * page + 64));
    EXPECT_EQ(permissions_at(reinterpret_cast<std::uintptr_t>(consumer_base + 3 * page)), "r--p");
}

TEST(MachOBinding, MissingStrongImportLeavesProviderAvailableForWeakRetry)
{
    using logic_compat::macho::bind_image;
    using logic_compat::macho::map_provider;
    auto provider = map_provider(binding_provider(false));
    ASSERT_TRUE(provider) << provider.error().message;
    auto bytes = single_dependency_consumer();
    put_le(bytes, fixup_payload + 88, 1 | (7U << 9));
    const auto error = bind_image(bytes, std::move(*provider));
    ASSERT_FALSE(error);
    EXPECT_EQ(error.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(error.error().message.find("_second"), std::string::npos);

    put_le(bytes, fixup_payload + 88, 1 | (1U << 8) | (7U << 9));
    const auto image = bind_image(bytes, std::move(*provider));
    ASSERT_TRUE(image) << image.error().message;
    EXPECT_EQ(pointer_at(image->consumer().host_base() + 3 * page + 16), 0);
}

TEST(MachOBinding, RejectsWrongInstallNameAndOutOfRangeAddend)
{
    using logic_compat::macho::bind_image;
    using logic_compat::macho::map_provider;
    auto provider = map_provider(binding_provider(true));
    ASSERT_TRUE(provider) << provider.error().message;
    auto bytes = single_dependency_consumer();
    constexpr auto dependency_name = first_library + dylib_command_size + 24;
    bytes[dependency_name] = std::byte{'c'};
    const auto wrong_library = bind_image(bytes, std::move(*provider));
    ASSERT_FALSE(wrong_library);
    EXPECT_EQ(wrong_library.error().code, ErrorCode::unsupported_binding);

    bytes[dependency_name] = std::byte{'b'};
    put_le(bytes, fixup_payload + 84, 4096);
    const auto bad_addend = bind_image(bytes, std::move(*provider));
    ASSERT_FALSE(bad_addend);
    EXPECT_EQ(bad_addend.error().code, ErrorCode::unsupported_binding);

    put_le(bytes, fixup_payload + 84, static_cast<std::uint32_t>(-256));
    const auto bound = bind_image(bytes, std::move(*provider));
    ASSERT_TRUE(bound) << bound.error().message;
    EXPECT_EQ(pointer_at(bound->consumer().host_base() + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(bound->provider().host_base() + 3 * page + 31));
}

namespace
{

constexpr std::size_t graph_exports = fixup_payload + 160;
constexpr std::uint32_t lc_reexport_dylib = 0x8000001f;

void add_section(std::vector<std::byte>& bytes, std::size_t segment, std::uint64_t address,
                 std::uint32_t file_offset, std::uint64_t size, std::string_view section_name,
                 unsigned type)
{
    constexpr std::size_t section_size = 80;
    std::uint32_t command_size = 0;
    std::memcpy(&command_size, bytes.data() + 20, sizeof(command_size));
    const auto end = 32 + command_size;
    const auto section = segment + segment_size;
    std::move_backward(bytes.data() + section, bytes.data() + end,
                       bytes.data() + end + section_size);
    std::fill_n(bytes.data() + section, section_size, std::byte{0});
    put_le(bytes, 20, command_size + section_size);
    put_le(bytes, segment + 4, segment_size + section_size);
    put_le(bytes, segment + 64, 1);
    const std::string_view segment_name = segment == data ? "__DATA" : "__TEXT";
    for (std::size_t index = 0; index < section_name.size(); ++index)
    {
        bytes[section + index] = static_cast<std::byte>(section_name[index]);
    }
    for (std::size_t index = 0; index < segment_name.size(); ++index)
    {
        bytes[section + 16 + index] = static_cast<std::byte>(segment_name[index]);
    }
    put_le(bytes, section + 32, address, 8);
    put_le(bytes, section + 40, size, 8);
    put_le(bytes, section + 48, file_offset);
    put_le(bytes, section + 64, type);
}

void add_init_offset(std::vector<std::byte>& bytes, std::uint32_t target)
{
    constexpr std::uint32_t offset = 516;
    put_le(bytes, text + 48, offset + 4, 8);
    add_section(bytes, text, image_base + offset, offset, 4, "__init_offsets", 0x16);
    put_le(bytes, offset, target);
}

std::vector<std::byte> graph_tail(std::uint64_t initializer_target)
{
    auto bytes = binding_provider(true);
    put_le(bytes, starts + 12, 20);
    put_le(bytes, data_starts + 22, 8, 2);
    constexpr std::uint32_t slot = data_file_offset + 8;
    put_le(bytes, slot, initializer_target, 8);
    add_section(bytes, data, image_base + 3 * page + 8, slot, 8, "__mod_init_func", 9);
    return bytes;
}

void graph_dependency_commands(std::vector<std::byte>& bytes,
                               std::initializer_list<std::string_view> dependencies,
                               bool has_exports, std::uint32_t load_command = 0x0c)
{
    constexpr std::size_t command_size = 48;
    std::uint32_t fixups_size = 0;
    std::memcpy(&fixups_size, bytes.data() + fixups_command + 4, sizeof(fixups_size));
    auto offset = fixups_command + fixups_size;
    std::fill(bytes.begin() + offset, bytes.begin() + text_file_offset, std::byte{0});
    for (const auto path : dependencies)
    {
        put_le(bytes, offset, load_command);
        put_le(bytes, offset + 4, command_size);
        put_le(bytes, offset + 8, 24);
        for (std::size_t index = 0; index < path.size(); ++index)
        {
            bytes[offset + 24 + index] = static_cast<std::byte>(path[index]);
        }
        offset += command_size;
    }
    if (has_exports)
    {
        put_le(bytes, offset, 0x80000033);
        put_le(bytes, offset + 4, 16);
        put_le(bytes, offset + 8, graph_exports);
        put_le(bytes, offset + 12, 29);
        offset += 16;
    }
    put_le(bytes, 16, 5 + dependencies.size() + static_cast<unsigned>(has_exports));
    put_le(bytes, 20, offset - 32);
    put_le(bytes, text + 48, offset, 8);
}

enum class WeakRecord
{
    done_only,
    use,
    declaration,
    strong_marker
};

constexpr auto first_export_flags = graph_exports + 11;
constexpr auto weak_table = fixup_payload + 16;
constexpr auto weak_slot = 3 * page + 8;
constexpr auto weak_export = 3 * page + 32;

auto classic_weak_image(WeakRecord record,
                        std::initializer_list<std::string_view> dependencies = {})
    -> std::vector<std::byte>
{
    auto bytes = binding_provider(false);
    std::fill_n(bytes.begin() + fixups_command, 48, std::byte{0});
    put_le(bytes, fixups_command, 0x80000022); // LC_DYLD_INFO_ONLY, replacing the chained command
    put_le(bytes, fixups_command + 4, 48);
    graph_dependency_commands(bytes, dependencies, false);
    put_le(bytes, fixups_command + 40, graph_exports);
    put_le(bytes, fixups_command + 44, 15); // single _first export from binding_provider(false)
    put_le(bytes, data + 60, 3);

    const bool strong = record == WeakRecord::strong_marker;
    put_le(bytes, 24, strong ? 0x8000 : 0x18000); // MH_WEAK_DEFINES, plus MH_BINDS_TO_WEAK
    bytes[first_export_flags] = strong ? std::byte{0} : std::byte{0x04};
    std::vector<std::uint8_t> weak;
    if (record != WeakRecord::done_only)
    {
        weak.push_back(strong ? 0x48 : 0x40); // BIND_SYMBOL_FLAGS_NON_WEAK_DEFINITION for a marker
        weak.insert(weak.end(), {'_', 'f', 'i', 'r', 's', 't', 0});
    }
    if (record == WeakRecord::use)
    {
        // As in the linked weak-definition fixture, the weak bind replaces a local rebase.
        constexpr std::array<std::uint8_t, 5> rebase{0x11, 0x22, 8, 0x51, 0};
        std::memcpy(bytes.data() + fixup_payload, rebase.data(), rebase.size());
        put_le(bytes, fixups_command + 8, fixup_payload);
        put_le(bytes, fixups_command + 12, rebase.size());
        put_le(bytes, data_file_offset + 8, image_base + weak_export, 8);
        weak.insert(weak.end(),
                    {0x51, 0x72, 8, 0x60, 0x7f, 0x90}); // pointer at __DATA+8, addend -1
    }
    weak.push_back(0);
    std::memcpy(bytes.data() + weak_table, weak.data(), weak.size());
    put_le(bytes, fixups_command + 24, weak_table);
    put_le(bytes, fixups_command + 28, weak.size());
    return bytes;
}

constexpr auto chained_first_export_flags = graph_exports + 20;
constexpr auto chained_first_slot = 3 * page + 4;
constexpr auto chained_second_slot = 3 * page + 16;
constexpr auto second_export = 3 * page + 64;
constexpr std::uint32_t mh_weak_defines = 0x8000;
constexpr std::uint8_t weak_lookup = 0xfd; // BIND_SPECIAL_DYLIB_WEAK_LOOKUP in a narrow import

// A chained dylib marked MH_WEAK_DEFINES that looks up _first and, as a weak import,
// _second through the weak-lookup ordinal. It exports both as regular symbols.
auto chained_weak_image(std::initializer_list<std::string_view> dependencies = {},
                        unsigned format = 2) -> std::vector<std::byte>
{
    auto bytes = binding_provider(true);
    const auto imports = binding_image(format);
    const unsigned entry_size = format == 1 ? 4 : (format == 2 ? 8 : 16);
    const auto payload_size = 80 + 2 * entry_size + 15;
    std::copy_n(imports.begin() + fixup_payload, payload_size, bytes.begin() + fixup_payload);
    std::copy_n(imports.begin() + first_fixup, 20, bytes.begin() + first_fixup);
    put_le(bytes, fixups_command + 12, payload_size);
    graph_dependency_commands(bytes, dependencies, true);
    put_le(bytes, 24, mh_weak_defines);
    put_le(bytes, data + 60, 3);
    const auto first_import = fixup_payload + 80;
    const auto second_import = first_import + entry_size;
    if (format == 3)
    {
        put_le(bytes, first_import, 0xff00 | weak_lookup, 8);
        put_le(bytes, first_import + 8, 257, 8);
        put_le(bytes, second_import,
               0xff00 | weak_lookup | (std::uint64_t{1} << 16) | (std::uint64_t{7} << 32), 8);
        put_le(bytes, second_import + 8, 0, 8);
    }
    else
    {
        put_le(bytes, first_import, weak_lookup);
        put_le(bytes, second_import, weak_lookup | (1U << 8) | (7U << 9));
        if (format == 2)
        {
            put_le(bytes, first_import + 4, 257);
            put_le(bytes, second_import + 4, 0);
        }
    }
    put_le(bytes, second_fixup, (std::uint64_t{1} << 63) | 1, 8);
    return bytes;
}

void rename_first_export(std::vector<std::byte>& bytes)
{
    bytes[graph_exports + 2] = std::byte{'x'};
}

void rename_second_export(std::vector<std::byte>& bytes)
{
    bytes[graph_exports + 11] = std::byte{'x'};
}

class MachOGraph : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        auto pattern = (std::filesystem::temp_directory_path() / "maccompat-bind-XXXXXX").string();
        const auto* directory = mkdtemp(pattern.data());
        ASSERT_NE(directory, nullptr);
        root_ = directory;
    }

    void TearDown() override
    {
        if (!root_.empty())
        {
            std::error_code status;
            std::filesystem::remove_all(root_, status);
            EXPECT_FALSE(status);
        }
    }

    void write_images(bool missing_strong)
    {
        auto entry = binding_image(2);
        put_le(entry, 12, 6);
        graph_dependency_commands(entry, {"@loader_path/tail", "@loader_path/middle"}, false);
        put_le(entry, fixup_payload + 88, 1 | (7U << 9));
        put_le(entry, fixup_payload + 92, 0);
        if (missing_strong)
        {
            entry[fixup_payload + 96] = std::byte{'x'};
        }
        add_init_offset(entry, 0x110);
        write("entry", entry);

        auto middle = binding_provider(true);
        const auto consumer = single_dependency_consumer();
        std::copy_n(consumer.begin() + fixup_payload, 111, middle.begin() + fixup_payload);
        std::copy_n(consumer.begin() + first_fixup, 20, middle.begin() + first_fixup);
        put_le(middle, fixups_command + 12, 111);
        graph_dependency_commands(middle, {"@loader_path/tail"}, true);
        add_init_offset(middle, 0x108);
        write("middle", middle);
        write("tail", graph_tail(0x100));
    }

    void write_umbrella_consumer(const char* name = "entry")
    {
        auto entry = single_dependency_consumer();
        graph_dependency_commands(entry, {"@loader_path/umbrella"}, false);
        write(name, entry);
    }

    void write(const char* name, const std::vector<std::byte>& bytes)
    {
        std::ofstream stream(root_ / name, std::ios::binary);
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        ASSERT_TRUE(stream);
    }

    void write_provider_with_unmapped_trie(const char* name, std::uint64_t size)
    {
        auto bytes = binding_provider(true);
        constexpr auto trie_offset = 1024U;
        bytes.resize(trie_offset + 29);
        std::copy_n(bytes.begin() + graph_exports, 29, bytes.begin() + trie_offset);
        put_le(bytes, first_library + dylib_command_size + 8, trie_offset);
        put_le(bytes, first_library + dylib_command_size + 12, size);
        write(name, bytes);
        std::filesystem::resize_file(root_ / name, trie_offset + size);
    }

    std::filesystem::path root_;
};

TEST_F(MachOGraph, AddressQueryExcludesReservationHolesAndPagePadding)
{
    auto bytes = binding_provider(true);
    graph_dependency_commands(bytes, {}, true);
    write("library", bytes);
    const auto graph = logic_compat::macho::bind_graph(root_ / "library", root_);
    ASSERT_TRUE(graph) << graph.error().message;
    const auto& mapping = graph->mappings().front();
    const auto* header = graph->image_header(0);
    ASSERT_EQ(header, mapping.host_base());
    EXPECT_FALSE(graph->address_info(nullptr));
    EXPECT_FALSE(graph->address_info(header + page));
    EXPECT_TRUE(graph->address_info(header + 3 * page));
    EXPECT_TRUE(graph->address_info(header + 4 * page));
    EXPECT_FALSE(graph->address_info(header + 4 * page + 1));
    EXPECT_FALSE(graph->address_info(header + mapping.size()));
}

TEST_F(MachOGraph, LaterStrongMarkerOverridesWeakUsesAcrossImages)
{
    write("entry",
          classic_weak_image(WeakRecord::use, {"@loader_path/weak", "@loader_path/strong"}));
    auto weak = classic_weak_image(WeakRecord::use);
    weak[graph_exports + 2] = std::byte{'x'}; // a use without a local _first definition
    write("weak", weak);
    write("strong", classic_weak_image(WeakRecord::strong_marker));

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 3U);
    const auto target =
        reinterpret_cast<std::uintptr_t>(bound->mappings()[2].host_base() + weak_export - 1);
    EXPECT_EQ(pointer_at(bound->mappings()[0].host_base() + weak_slot), target);
    EXPECT_EQ(pointer_at(bound->mappings()[1].host_base() + weak_slot), target);
}

TEST_F(MachOGraph, FirstWeakDeclarationInLoadOrderWinsWithoutItsOwnUse)
{
    write("entry", classic_weak_image(WeakRecord::declaration, {"@loader_path/leaf"}));
    write("leaf", classic_weak_image(WeakRecord::use));

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 2U);
    EXPECT_EQ(pointer_at(bound->mappings()[1].host_base() + weak_slot),
              reinterpret_cast<std::uintptr_t>(bound->mappings()[0].host_base() + weak_export - 1));
}

TEST_F(MachOGraph, FlaggedSiblingWeakExportPrecedesGrandchildInLoadOrder)
{
    auto entry =
        classic_weak_image(WeakRecord::use, {"@loader_path/branch", "@loader_path/sibling"});
    entry[graph_exports + 2] = std::byte{'x'};
    write("entry", entry);

    auto branch = binding_provider(false); // strong _first without MH_WEAK_DEFINES
    graph_dependency_commands(branch, {"@loader_path/grandchild"}, true);
    write("branch", branch);
    write("grandchild", classic_weak_image(WeakRecord::declaration));
    auto sibling = classic_weak_image(WeakRecord::declaration);
    put_le(sibling, fixups_command + 24, 0, 8); // eligible weak export, no weak-bind table
    write("sibling", sibling);

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 4U);
    const auto& dependencies = bound->graph().images[0].dependencies;
    ASSERT_EQ(dependencies.size(), 2U);
    const auto sibling_index = dependencies[1].image_index;
    ASSERT_TRUE(sibling_index);
    EXPECT_EQ(pointer_at(bound->mappings()[0].host_base() + weak_slot),
              reinterpret_cast<std::uintptr_t>(bound->mappings()[*sibling_index].host_base() +
                                               weak_export - 1));
}

TEST_F(MachOGraph, RetainsOnlyTheEligibleTriePastItsLastOrdinaryConsumerForWeakLookup)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::HostImage;
    using logic_compat::macho::detail::GraphBinder;

    auto winner = binding_provider(false);
    put_le(winner, 24, 0x8000); // MH_WEAK_DEFINES, without a weak-bind stream
    winner[first_export_flags] = std::byte{0x04};
    put_le(winner, linkedit + 48, graph_exports - fixup_payload, 8); // trie is outside __LINKEDIT
    write("winner", winner);
    write_provider_with_unmapped_trie("ordinary", 512);

    auto middle = single_dependency_consumer();
    graph_dependency_commands(
        middle, {"@loader_path/ordinary", "@loader_path/host", "@loader_path/winner"}, false);
    put_le(middle, fixup_payload + 88, 2 | (7U << 9)); // bind _second from the host
    write("middle", middle);
    auto entry = classic_weak_image(WeakRecord::use, {"@loader_path/middle"});
    put_le(entry, 24, 0x10000);               // MH_BINDS_TO_WEAK only
    put_le(entry, fixups_command + 40, 0, 8); // no local export
    entry.resize(3072);
    write("entry", entry);

    std::vector<std::string> host_probes;
    const auto resolve = [](std::string_view symbol, void* context) -> std::uintptr_t
    {
        static_cast<std::vector<std::string>*>(context)->emplace_back(symbol);
        return reinterpret_cast<std::uintptr_t>(context);
    };
    const std::array hosts{HostImage{"@loader_path/host", {}, resolve, &host_probes}};
    const auto bind = [&](std::size_t budget)
    {
        return GraphBinder::bind(root_ / "entry", root_, AbsoluteInstallNames::host_paths, hosts,
                                 budget);
    };

    constexpr std::size_t winner_trie_bytes = 15; // the single _first export
    const auto budget = entry.size() + winner_trie_bytes;
    const auto bound = bind(budget);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 5U);
    const auto* ordinary = bound->mappings()[2].host_base();
    const auto* middle_base = bound->mappings()[1].host_base();
    EXPECT_EQ(pointer_at(middle_base + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(ordinary + weak_export + 257 + 255));
    EXPECT_EQ(pointer_at(middle_base + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(&host_probes));
    EXPECT_EQ(host_probes, std::vector<std::string>{"_second"});
    EXPECT_EQ(pointer_at(bound->mappings()[0].host_base() + weak_slot),
              reinterpret_cast<std::uintptr_t>(bound->mappings()[4].host_base() + weak_export - 1));

    const auto short_budget = bind(budget - 1);
    ASSERT_FALSE(short_budget);
    EXPECT_EQ(short_budget.error().code, ErrorCode::io);
    EXPECT_NE(short_budget.error().message.find((root_ / "entry").string()), std::string::npos);
    EXPECT_NE(short_budget.error().message.find("graph source size limit"), std::string::npos);
}

TEST_F(MachOGraph, WeakStreamsWithoutWritesReleaseTriesAfterTheirOrdinaryConsumers)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::detail::GraphBinder;

    auto middle = single_dependency_consumer();
    graph_dependency_commands(middle, {"@loader_path/leaf"}, true);
    constexpr std::size_t middle_trie_size = 29;
    const auto exports = binding_provider(true);
    std::copy_n(exports.begin() + graph_exports, middle_trie_size, middle.begin() + graph_exports);
    write("middle", middle);

    auto entry = single_dependency_consumer();
    graph_dependency_commands(entry, {"@loader_path/middle"}, false);
    entry.resize(3072);
    write("entry", entry);
    const auto budget = entry.size() + middle_trie_size;
    const auto bind = [&](std::size_t limit)
    {
        return GraphBinder::bind(root_ / "entry", root_, AbsoluteInstallNames::host_paths, {},
                                 limit);
    };

    for (const auto record :
         {WeakRecord::done_only, WeakRecord::strong_marker, WeakRecord::declaration})
    {
        auto leaf = classic_weak_image(record);
        SCOPED_TRACE(std::to_integer<unsigned>(leaf[weak_table]));
        put_le(leaf, linkedit + 48, graph_exports - fixup_payload, 8); // unmapped leaf trie
        write("leaf", leaf);

        const auto short_budget = bind(budget - 1);
        ASSERT_FALSE(short_budget);
        EXPECT_EQ(short_budget.error().code, ErrorCode::io);
        EXPECT_NE(short_budget.error().message.find((root_ / "entry").string()), std::string::npos);
        EXPECT_NE(short_budget.error().message.find("graph source size limit"), std::string::npos);

        const auto bound = bind(budget);
        EXPECT_TRUE(bound) << bound.error().message;
        if (bound)
        {
            ASSERT_EQ(bound->mappings().size(), 3U);
            const auto* middle_base = bound->mappings()[1].host_base();
            const auto* leaf_base = bound->mappings()[2].host_base();
            EXPECT_EQ(pointer_at(middle_base + 3 * page + 4),
                      reinterpret_cast<std::uintptr_t>(leaf_base + weak_export + 257 + 255));
            EXPECT_EQ(pointer_at(bound->mappings()[0].host_base() + 3 * page + 4),
                      reinterpret_cast<std::uintptr_t>(middle_base + weak_export + 257 + 255));
        }
    }
}

TEST_F(MachOGraph, WeakImportFlagOnAClassicUseStillRequiresACoalescedWinner)
{
    auto entry = classic_weak_image(WeakRecord::use, {"@loader_path/leaf"});
    entry[weak_table] = std::byte{0x41};   // SET_SYMBOL with BIND_SYMBOL_FLAGS_WEAK_IMPORT
    entry[weak_table + 12] = std::byte{0}; // zero addend, including on a miss
    put_le(entry, fixups_command + 40, 0, 8);
    write("entry", entry);
    auto leaf = classic_weak_image(WeakRecord::declaration);
    write("leaf", leaf);

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 2U);
    EXPECT_EQ(pointer_at(bound->mappings()[0].host_base() + weak_slot),
              reinterpret_cast<std::uintptr_t>(bound->mappings()[1].host_base() + weak_export));

    leaf[graph_exports + 2] = std::byte{'x'};
    write("leaf", leaf);
    const auto missing = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::unresolved_symbol) << missing.error().message;
    EXPECT_NE(missing.error().message.find("_first"), std::string::npos);
}

TEST_F(MachOGraph, RejectsWeakUseWithAbsentExportOrUnsupportedWinner)
{
    auto entry = classic_weak_image(WeakRecord::use);
    entry[graph_exports + 2] = std::byte{'x'};
    write("entry", entry);
    const auto missing = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::unresolved_symbol) << missing.error().message;
    EXPECT_NE(missing.error().message.find("_first"), std::string::npos) << missing.error().message;

    write("entry", classic_weak_image(WeakRecord::use, {"@loader_path/strong"}));
    auto strong = classic_weak_image(WeakRecord::strong_marker);
    strong[first_export_flags] = std::byte{1}; // thread-local export
    write("strong", strong);
    const auto unsupported = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(unsupported);
    EXPECT_EQ(unsupported.error().code, ErrorCode::unsupported_binding)
        << unsupported.error().message;
}

TEST_F(MachOGraph, ValidatesOnlyTheWinningWeakExportKind)
{
    auto entry = classic_weak_image(WeakRecord::use, {"@loader_path/later"});
    write("entry", entry);
    auto later = classic_weak_image(WeakRecord::declaration);
    later[first_export_flags] = std::byte{0x05}; // weak thread-local export
    write("later", later);
    const auto first = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(first) << first.error().message;
    const auto* base = first->mappings()[0].host_base();
    EXPECT_EQ(pointer_at(base + weak_slot), reinterpret_cast<uptr>(base + weak_export - 1));

    entry[first_export_flags] = std::byte{0x05};
    write("entry", entry);
    write("later", classic_weak_image(WeakRecord::strong_marker));
    const auto strong = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(strong) << strong.error().message;
    EXPECT_EQ(pointer_at(strong->mappings()[0].host_base() + weak_slot),
              reinterpret_cast<uptr>(strong->mappings()[1].host_base() + weak_export - 1));
}

TEST_F(MachOGraph, ChecksWeakUseAddendAgainstWinningSegment)
{
    write("entry", classic_weak_image(WeakRecord::use, {"@loader_path/strong"}));
    auto strong = classic_weak_image(WeakRecord::strong_marker);
    strong[first_export_flags + 1] =
        std::byte{0x80}; // export exactly __DATA+0; -1 leaves the segment
    write("strong", strong);
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::unsupported_binding) << bound.error().message;
    EXPECT_NE(bound.error().message.find("addend"), std::string::npos) << bound.error().message;
}

TEST_F(MachOGraph, ChainedWeakLookupBindsEveryImageToTheFirstFlaggedDefinitionInLoadOrder)
{
    for (unsigned format = 1; format <= 3; ++format)
    {
        SCOPED_TRACE(format);
        auto entry = chained_weak_image({"@loader_path/first", "@loader_path/second"}, format);
        rename_first_export(entry);
        rename_second_export(entry);
        write("entry", entry);
        auto first = chained_weak_image({}, format);
        first[chained_first_export_flags] = std::byte{0x04}; // EXPORT_SYMBOL_FLAGS_WEAK_DEFINITION
        rename_second_export(first);
        write("first", first);
        auto second = chained_weak_image({}, format);
        second[chained_first_export_flags] = std::byte{0x04};
        write("second", second);

        const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
        ASSERT_TRUE(bound) << bound.error().message;
        ASSERT_EQ(bound->mappings().size(), 3U);
        const auto addend = (format == 1 ? 0U : 257U) + 255U;
        const auto first_target = reinterpret_cast<std::uintptr_t>(
            bound->mappings()[1].host_base() + weak_export + addend);
        const auto second_target =
            reinterpret_cast<std::uintptr_t>(bound->mappings()[2].host_base() + second_export);
        for (const auto& mapping : bound->mappings())
        {
            EXPECT_EQ(pointer_at(mapping.host_base() + chained_first_slot), first_target);
            EXPECT_EQ(pointer_at(mapping.host_base() + chained_second_slot), second_target);
        }
    }
}

TEST_F(MachOGraph, ChainedWeakLookupPrefersAStrongDefinitionOnlyFromAnImageMarkedWeakDefines)
{
    auto entry = chained_weak_image({"@loader_path/later"});
    entry[chained_first_export_flags] = std::byte{0x04};
    write("entry", entry);
    auto later = chained_weak_image();
    write("later", later);
    const auto slots = [&]
    {
        const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
        EXPECT_TRUE(bound) << bound.error().message;
        std::array<std::ptrdiff_t, 2> owners{-1, -1};
        if (bound && bound->mappings().size() == 2)
        {
            for (std::size_t image = 0; image < 2; ++image)
            {
                const auto slot =
                    pointer_at(bound->mappings()[image].host_base() + chained_first_slot);
                for (std::size_t owner = 0; owner < 2; ++owner)
                {
                    const auto* base = bound->mappings()[owner].host_base();
                    if (slot == reinterpret_cast<std::uintptr_t>(base + weak_export + 512))
                    {
                        owners[image] = static_cast<std::ptrdiff_t>(owner);
                    }
                }
            }
        }
        return owners;
    };
    EXPECT_EQ(slots(), (std::array<std::ptrdiff_t, 2>{1, 1})) << "later strong definition";

    later[chained_first_export_flags] = std::byte{0x04};
    write("later", later);
    EXPECT_EQ(slots(), (std::array<std::ptrdiff_t, 2>{0, 0})) << "two weak definitions";

    later[chained_first_export_flags] = std::byte{0};
    put_le(later, 24, 0x10000); // MH_BINDS_TO_WEAK without MH_WEAK_DEFINES
    write("later", later);
    EXPECT_EQ(slots(), (std::array<std::ptrdiff_t, 2>{0, 0})) << "unmarked strong definition";
}

TEST_F(MachOGraph, ChainedWeakLookupMissFailsUnlessTheImportIsWeak)
{
    auto entry = chained_weak_image({"@loader_path/unmarked"});
    put_le(entry, 24, 0); // the importer's own exports are searched only if it is marked
    write("entry", entry);
    auto unmarked = chained_weak_image();
    put_le(unmarked, 24, 0x10000); // MH_BINDS_TO_WEAK alone does not make a provider
    write("unmarked", unmarked);
    const auto missing = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::unresolved_symbol) << missing.error().message;
    EXPECT_NE(missing.error().message.find("_first"), std::string::npos) << missing.error().message;

    // With the weak-import flag and no addend the same miss binds null, as for _second.
    const auto optional_first = [](std::vector<std::byte> image)
    {
        put_le(image, fixup_payload + 80, weak_lookup | (1U << 8));
        put_le(image, fixup_payload + 84, 0);
        put_le(image, first_fixup, (std::uint64_t{1} << 63) | (std::uint64_t{3} << 51), 8);
        return image;
    };
    write("entry", optional_first(entry));
    write("unmarked", optional_first(unmarked));
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 2U);
    for (const auto& mapping : bound->mappings())
    {
        EXPECT_EQ(pointer_at(mapping.host_base() + chained_first_slot), 0U);
        EXPECT_EQ(pointer_at(mapping.host_base() + chained_second_slot), 0U);
    }

    auto offset = entry;
    put_le(offset, fixup_payload + 80, weak_lookup | (1U << 8)); // keeps its addend of 257
    write("entry", offset);
    const auto addend = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(addend);
    EXPECT_EQ(addend.error().code, ErrorCode::unsupported_binding) << addend.error().message;
}

TEST_F(MachOGraph, ChainedWeakLookupWithoutASlotIsStillResolved)
{
    auto entry = chained_weak_image();
    rename_first_export(entry);
    // Both slots now name _second, leaving the _first import unused.
    put_le(entry, first_fixup, (std::uint64_t{1} << 63) | (std::uint64_t{3} << 51) | 1, 8);
    write("entry", entry);
    const auto missing = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::unresolved_symbol) << missing.error().message;
    EXPECT_NE(missing.error().message.find("_first"), std::string::npos) << missing.error().message;

    const auto binds_both_slots_to_second = [&]
    {
        const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
        ASSERT_TRUE(bound) << bound.error().message;
        const auto* base = bound->mappings()[0].host_base();
        const auto second = reinterpret_cast<std::uintptr_t>(base + second_export);
        EXPECT_EQ(pointer_at(base + chained_first_slot), second);
        EXPECT_EQ(pointer_at(base + chained_second_slot), second);
    };
    // No pointer carries the addend of a missing weak import that has no slot.
    auto optional = entry;
    put_le(optional, fixup_payload + 80, weak_lookup | (1U << 8));
    write("entry", optional);
    binds_both_slots_to_second();

    entry[graph_exports + 2] = std::byte{'_'};
    write("entry", entry);
    binds_both_slots_to_second();
}

TEST_F(MachOGraph, ChainedWeakLookupRejectsReadOnlySlotsAndUnsupportedWinners)
{
    auto entry = chained_weak_image();
    put_le(entry, data + 60, 1); // the slot's segment is mapped read-only
    write("entry", entry);
    const auto read_only = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(read_only);
    EXPECT_EQ(read_only.error().code, ErrorCode::unsupported_binding) << read_only.error().message;
    EXPECT_NE(read_only.error().message.find("writable"), std::string::npos)
        << read_only.error().message;

    // The requirement does not depend on the lookup: these slots would both stay null.
    auto unbound = entry;
    rename_first_export(unbound);
    rename_second_export(unbound);
    put_le(unbound, fixup_payload + 80, weak_lookup | (1U << 8));
    put_le(unbound, fixup_payload + 84, 0);
    put_le(unbound, first_fixup, (std::uint64_t{1} << 63) | (std::uint64_t{3} << 51), 8);
    write("entry", unbound);
    const auto null_slots = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(null_slots);
    EXPECT_EQ(null_slots.error().code, ErrorCode::unsupported_binding)
        << null_slots.error().message;
    EXPECT_NE(null_slots.error().message.find("writable"), std::string::npos)
        << null_slots.error().message;
    put_le(unbound, data + 60, 3);
    write("entry", unbound);
    const auto writable = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(writable) << writable.error().message;
    EXPECT_EQ(pointer_at(writable->mappings()[0].host_base() + chained_first_slot), 0U);
    EXPECT_EQ(pointer_at(writable->mappings()[0].host_base() + chained_second_slot), 0U);

    put_le(entry, data + 60, 3);
    entry[chained_first_export_flags] = std::byte{1}; // thread-local export
    write("entry", entry);
    const auto thread_local_winner = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(thread_local_winner);
    EXPECT_EQ(thread_local_winner.error().code, ErrorCode::unsupported_binding)
        << thread_local_winner.error().message;

    entry[chained_first_export_flags] = std::byte{0};
    put_le(entry, fixup_payload + 84, 2 * page); // leaves the winner's segment
    write("entry", entry);
    const auto addend = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(addend);
    EXPECT_EQ(addend.error().code, ErrorCode::unsupported_binding) << addend.error().message;
    EXPECT_NE(addend.error().message.find("addend"), std::string::npos) << addend.error().message;
}

TEST_F(MachOGraph, OtherSpecialOrdinalsAndClassicExplicitWeakLookupStayUnsupported)
{
    for (const unsigned ordinal : {0x00U, 0xffU, 0xfeU}) // self, main executable, flat lookup
    {
        SCOPED_TRACE(ordinal);
        auto entry = chained_weak_image();
        put_le(entry, fixup_payload + 80, ordinal);
        write("entry", entry);
        const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
        ASSERT_FALSE(bound);
        EXPECT_EQ(bound.error().code, ErrorCode::unsupported_binding) << bound.error().message;
        EXPECT_NE(bound.error().message.find("library ordinal"), std::string::npos)
            << bound.error().message;
    }

    auto classic = classic_weak_image(WeakRecord::declaration);
    constexpr auto bind_table = fixup_payload + 64;
    // SET_DYLIB_SPECIAL_IMM(-3), pointer type, __DATA+8, _first, DO_BIND, DONE
    constexpr std::array<std::uint8_t, 14> bind{0x3d, 0x51, 0x72, 8,   0x40, '_',  'f',
                                                'i',  'r',  's',  't', 0,    0x90, 0};
    std::memcpy(classic.data() + bind_table, bind.data(), bind.size());
    put_le(classic, fixups_command + 16, bind_table);
    put_le(classic, fixups_command + 20, bind.size());
    write("entry", classic);
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::unsupported_binding) << bound.error().message;
    EXPECT_NE(bound.error().message.find("library ordinal"), std::string::npos)
        << bound.error().message;
}

TEST(MachOBinding, DirectBindingAcceptsWeakDeclarationsAndStrongMarkersWithoutWrites)
{
    constexpr std::uintptr_t original = 0x12345678;
    auto provider_bytes = binding_provider(false);
    provider_bytes[graph_exports + 2] = std::byte{'x'}; // the provider does not export _first
    for (const auto record : {WeakRecord::strong_marker, WeakRecord::declaration})
    {
        auto entry = classic_weak_image(record, {"b"});
        SCOPED_TRACE(std::to_integer<unsigned>(entry[weak_table]));
        put_le(entry, data_file_offset + 8, original, 8);
        auto provider = logic_compat::macho::map_provider(provider_bytes);
        ASSERT_TRUE(provider) << provider.error().message;
        const auto bound = logic_compat::macho::bind_image(entry, std::move(*provider));
        ASSERT_TRUE(bound) << bound.error().message;
        EXPECT_EQ(pointer_at(bound->consumer().host_base() + weak_slot), original);
    }
}

TEST(MachOBinding, DirectBindingRejectsGraphWideWeakUses)
{
    auto provider = logic_compat::macho::map_provider(binding_provider(true));
    ASSERT_TRUE(provider) << provider.error().message;
    const auto classic = logic_compat::macho::bind_image(classic_weak_image(WeakRecord::use, {"b"}),
                                                         std::move(*provider));
    ASSERT_FALSE(classic);

    auto entry = single_dependency_consumer();
    put_le(entry, fixup_payload + 80, 0xfd);
    const auto chained = logic_compat::macho::bind_image(entry, std::move(*provider));
    ASSERT_FALSE(chained);
    EXPECT_EQ(chained.error().code, ErrorCode::unsupported_binding) << chained.error().message;
}

constexpr std::uint64_t far_slice_offset = (std::uint64_t{1} << 32) + page;

void write_sparse_universal(const std::filesystem::path& path, const std::vector<std::byte>& intel)
{
    std::vector<std::byte> header(page + 32);
    put_be(header, 0, 0xcafebabf);
    put_be(header, 4, 2);
    put_be(header, 8, 0x0100000c);
    put_be(header, 16, page, 8);
    put_be(header, 24, far_slice_offset - page, 8);
    put_be(header, 32, 12);
    put_be(header, 40, 0x01000007);
    put_be(header, 44, 3);
    put_be(header, 48, far_slice_offset, 8);
    put_be(header, 56, intel.size(), 8);
    put_be(header, 64, 12);
    put_le(header, page, 0xfeedfacf);
    put_le(header, page + 4, 0x0100000c);
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(header.data()), header.size());
    stream.seekp(far_slice_offset);
    stream.write(reinterpret_cast<const char*>(intel.data()), intel.size());
    ASSERT_TRUE(stream);
}

TEST_F(MachOGraph, BindsSelectedSlicesWithoutReadingLargeForeignPayloads)
{
    auto entry = single_dependency_consumer();
    graph_dependency_commands(entry, {"@loader_path/tail"}, false);
    write_sparse_universal(root_ / "entry", entry);
    write_sparse_universal(root_ / "tail", binding_provider(true));
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 2U);
    for (const auto& image : bound->inspections())
    {
        EXPECT_EQ(image.slice_offset, far_slice_offset);
        EXPECT_EQ(image.slice_size, entry.size());
        EXPECT_EQ(image.slices.size(), 2U);
    }
    const auto* consumer = bound->mappings()[0].host_base();
    const auto* provider = bound->mappings()[1].host_base();
    EXPECT_EQ(pointer_at(consumer + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(provider + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(consumer + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(provider + 3 * page + 64));

    const auto limited = logic_compat::macho::inspect_file(
        root_ / "entry", {.maximum_file_bytes = far_slice_offset});
    ASSERT_FALSE(limited);
    EXPECT_EQ(limited.error().code, ErrorCode::io);
}

TEST_F(MachOGraph, ReportsContainerOffsetsAndValidatesUnselectedHeaders)
{
    const auto path = root_ / "entry";
    auto intel = image_bytes();
    put_le(intel, 20, intel.size());
    write_sparse_universal(path, intel);
    const auto malformed = logic_compat::macho::discover_dependencies(path, root_);
    ASSERT_FALSE(malformed);
    EXPECT_EQ(malformed.error().code, ErrorCode::malformed);
    EXPECT_EQ(malformed.error().offset, far_slice_offset + 20);

    std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
    file.seekp(page + 4);
    file.put('\0');
    file.close();
    ASSERT_TRUE(file);
    const auto mismatch = logic_compat::macho::discover_dependencies(path, root_);
    ASSERT_FALSE(mismatch);
    EXPECT_EQ(mismatch.error().code, ErrorCode::malformed);
    EXPECT_EQ(mismatch.error().offset, page + 4);
}

auto host_consumer() -> std::vector<std::byte>
{
    auto middle = single_dependency_consumer();
    graph_dependency_commands(middle, {"@loader_path/host"}, false);
    put_le(middle, fixup_payload + 84, 0);
    put_le(middle, first_fixup, (std::uint64_t{1} << 63) | (std::uint64_t{3} << 51), 8);
    return middle;
}

TEST_F(MachOGraph, RevalidatesTheContainerAndRejectsChangedBytesBeforeStaging)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::HostImage;
    auto entry = binding_provider(false);
    graph_dependency_commands(entry, {"@loader_path/middle"}, false);
    write("middle", host_consumer());

    struct Mutation
    {
        std::filesystem::path path;
        std::uint64_t offset;
        char value;
        bool written = false;
    };
    const auto check = [&](std::uint64_t position, char value, ErrorCode code,
                           std::uint64_t error_offset, std::string_view message, bool thin = false)
    {
        Mutation mutation{root_ / "entry", position, value};
        if (thin)
        {
            write("entry", entry);
        }
        else
        {
            write_sparse_universal(mutation.path, entry);
        }
        const auto resolve = [](std::string_view, void* context) -> std::uintptr_t
        {
            auto& state = *static_cast<Mutation*>(context);
            std::fstream file(state.path, std::ios::binary | std::ios::in | std::ios::out);
            file.seekp(state.offset);
            file.put(state.value);
            file.close();
            state.written = static_cast<bool>(file);
            return reinterpret_cast<std::uintptr_t>(context);
        };
        const std::array hosts{HostImage{"@loader_path/host", {}, resolve, &mutation}};
        const auto bound = logic_compat::macho::bind_graph(mutation.path, root_,
                                                           AbsoluteInstallNames::host_paths, hosts);
        ASSERT_TRUE(mutation.written);
        ASSERT_FALSE(bound);
        EXPECT_EQ(bound.error().code, code);
        EXPECT_EQ(bound.error().offset, error_offset);
        EXPECT_NE(bound.error().message.find(message), std::string::npos) << bound.error().message;
    };
    check(far_slice_offset + data_file_offset, 'X', ErrorCode::io, far_slice_offset,
          "changed since dependency discovery");
    check(page + 4, '\0', ErrorCode::malformed, page + 4, "does not match");
    check(35, 11, ErrorCode::io, far_slice_offset, "changed since dependency discovery");
    check(entry.size(), 'X', ErrorCode::io, 0, "changed since dependency discovery", true);
}

TEST_F(MachOGraph, RevalidatesReservedUmbrellaBeforePopulatingIt)
{
    using namespace logic_compat::macho;
    auto umbrella = binding_provider(true);
    graph_dependency_commands(umbrella, {"@loader_path/overlay"}, true, lc_reexport_dylib);
    write("umbrella", umbrella);
    auto overlay = host_consumer();
    graph_dependency_commands(overlay, {"@loader_path/host", "@loader_path/umbrella"}, false);
    write("overlay", overlay);

    struct Mutation
    {
        std::filesystem::path path;
        bool written = false;
    } mutation{root_ / "umbrella"};
    const auto change_umbrella = [](std::string_view, void* context) -> uptr
    {
        auto& state = *static_cast<Mutation*>(context);
        std::fstream file(state.path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(data_file_offset);
        file.put('X');
        file.close();
        state.written = static_cast<bool>(file);
        return reinterpret_cast<uptr>(context);
    };
    const std::array hosts{HostImage{"@loader_path/host", {}, change_umbrella, &mutation}};
    const auto bound = bind_graph(mutation.path, root_, AbsoluteInstallNames::host_paths, hosts);
    ASSERT_TRUE(mutation.written);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::io);
    EXPECT_NE(
        bound.error().message.find("umbrella: Mach-O source changed since dependency discovery"),
        std::string::npos);
}

TEST_F(MachOGraph, ConfinesStagingToTheValidatedProviderRoot)
{
    using namespace logic_compat::macho;
    const auto providers = root_ / "providers";
    const auto elsewhere = root_ / "elsewhere";
    std::filesystem::create_directories(providers / "nested");
    std::filesystem::create_directory(elsewhere);
    auto entry = binding_provider(false);
    graph_dependency_commands(entry, {"@loader_path/middle", "@loader_path/alias"}, false);
    write("providers/entry", entry);
    write("providers/middle", host_consumer());
    const auto tail = binding_provider(true);
    write("providers/nested/tail", tail);
    write("elsewhere/tail", tail);
    std::filesystem::create_symlink("nested/tail", providers / "alias");

    struct ReplaceDirectory
    {
        std::filesystem::path providers;
        std::filesystem::path destination;
        std::error_code error;
        bool attempted = false;
    } replacement{providers, elsewhere, {}};
    const auto resolve = [](std::string_view, void* context) -> std::uintptr_t
    {
        auto& state = *static_cast<ReplaceDirectory*>(context);
        if (!std::exchange(state.attempted, true))
        {
            const auto nested = state.providers / "nested";
            std::filesystem::rename(nested, state.providers / "original", state.error);
            if (!state.error)
            {
                std::filesystem::create_directory_symlink(state.destination, nested, state.error);
            }
        }
        return reinterpret_cast<std::uintptr_t>(context);
    };
    const std::array hosts{HostImage{"@loader_path/host", {}, resolve, &replacement}};
    const auto bound =
        bind_graph(providers / "entry", providers, AbsoluteInstallNames::host_paths, hosts);
    ASSERT_TRUE(replacement.attempted);
    ASSERT_FALSE(replacement.error);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::io);
    EXPECT_NE(bound.error().message.find("cannot open canonical path within its authority"),
              std::string::npos)
        << bound.error().message;
}

TEST_F(MachOGraph, RetainsSeparateDirectoryAnchorsForProviderRootAndExplicitEntry)
{
    using namespace logic_compat::macho;
    const auto providers = root_ / "providers";
    const auto app = root_ / "app";
    std::filesystem::create_directory(providers);
    std::filesystem::create_directory(app);
    auto entry = binding_provider(false);
    graph_dependency_commands(entry, {"/middle", "/tail-alias"}, false);
    write("app/entry", entry);
    write("providers/middle", host_consumer());
    write("providers/tail", binding_provider(true));
    std::filesystem::create_symlink("tail", providers / "tail-alias");
    std::filesystem::create_symlink("app/entry", root_ / "entry-alias");
    std::filesystem::create_directory_symlink("providers", root_ / "providers-alias");

    struct RelocateAuthorities
    {
        const std::filesystem::path& root;
        std::error_code error;
        bool attempted = false;
    } relocation{root_, {}};
    const auto resolve = [](std::string_view, void* context) -> std::uintptr_t
    {
        auto& state = *static_cast<RelocateAuthorities*>(context);
        if (!std::exchange(state.attempted, true))
        {
            std::filesystem::rename(state.root / "providers", state.root / "saved-providers",
                                    state.error);
            if (!state.error)
            {
                std::filesystem::rename(state.root / "app", state.root / "saved-app", state.error);
            }
        }
        return reinterpret_cast<std::uintptr_t>(context);
    };
    const std::array hosts{HostImage{"@loader_path/host", {}, resolve, &relocation}};
    const auto bound = bind_graph(root_ / "entry-alias", root_ / "providers-alias",
                                  AbsoluteInstallNames::under_provider_root, hosts);
    ASSERT_TRUE(relocation.attempted);
    ASSERT_FALSE(relocation.error);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->graph().images.size(), 4U);
    EXPECT_EQ(bound->graph().images[0].path, app / "entry");
    EXPECT_EQ(bound->graph().images[3].path, providers / "tail");
}

TEST_F(MachOGraph, ReadsSizeAndBytesFromTheOpenedDescriptor)
{
    using namespace logic_compat::macho;
    const auto bytes = image_bytes();
    write("entry", bytes);
    const auto directory = detail::open_source_directory(std::filesystem::canonical(root_));
    ASSERT_TRUE(directory) << directory.error().message;
    const auto opened = detail::open_image_file(*directory, "entry");
    ASSERT_TRUE(opened) << opened.error().message;
    std::filesystem::rename(root_ / "entry", root_ / "original");
    write("entry", std::vector<std::byte>(bytes.size() + 1));
    const auto source = detail::read_image_source(*opened, {.maximum_file_bytes = bytes.size()});
    ASSERT_TRUE(source) << source.error().message;
    EXPECT_TRUE(std::ranges::equal(source->slice.view(), bytes));
}

TEST_F(MachOGraph, RejectsNonregularSources)
{
    using namespace logic_compat::macho;
    const auto path = root_ / "fifo";
    ASSERT_EQ(::mkfifo(path.c_str(), 0600), 0);
    const auto inspected = inspect_file(path);
    ASSERT_FALSE(inspected);
    EXPECT_EQ(inspected.error().code, ErrorCode::io);
    EXPECT_NE(inspected.error().message.find("not a regular file"), std::string::npos);
    const auto bound = bind_graph(path, root_);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::io);
    EXPECT_NE(bound.error().message.find("not a regular file"), std::string::npos);
}

TEST_F(MachOGraph, DoesNotWaitForAConflictingSourceLease)
{
    using namespace logic_compat::macho;
    const auto path = root_ / "entry";
    write("entry", image_bytes());
    constexpr int leases_unavailable = 77;
    const auto child = ::fork();
    ASSERT_GE(child, 0);
    if (child == 0)
    {
        std::signal(SIGIO, SIG_IGN);
        ::alarm(5);
        const int fd = ::open(path.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0)
        {
            std::perror("cannot open test file for a lease");
            _exit(2);
        }
        if (::fcntl(fd, F_SETLEASE, F_WRLCK) < 0)
        {
            const std::error_code error(errno, std::generic_category());
            int leases_enabled = 1;
            std::ifstream("/proc/sys/fs/leases-enable") >> leases_enabled;
            if (error == std::errc::operation_not_supported ||
                error == std::errc::function_not_supported || leases_enabled == 0)
            {
                _exit(leases_unavailable);
            }
            std::fprintf(stderr, "cannot acquire test file lease: %s\n", error.message().c_str());
            _exit(2);
        }
        const auto source = inspect_file(path);
        _exit(!source && source.error().code == ErrorCode::io ? 0 : 1);
    }
    int status;
    pid_t waited;
    do
    {
        waited = ::waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    ASSERT_EQ(waited, child);
    ASSERT_TRUE(WIFEXITED(status)) << "Lease test child did not exit normally";
    if (WEXITSTATUS(status) == leases_unavailable)
    {
        GTEST_SKIP() << "File leases are unavailable";
    }
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

TEST_F(MachOGraph, RejectsAnAliasResolvedInAReplacementProviderRoot)
{
    namespace fs = std::filesystem;
    using namespace logic_compat::macho;
    const auto providers = fs::canonical(root_) / "providers";
    fs::create_directory(providers);
    const auto bytes = binding_provider(true);
    write("providers/tail", bytes);
    auto anchored = detail::open_source_directory(providers);
    ASSERT_TRUE(anchored) << anchored.error().message;
    detail::SourceAuthorities authorities;
    authorities.root_path = providers;
    authorities.root = std::move(*anchored);

    fs::rename(providers, root_ / "old-providers");
    fs::create_directory(providers);
    write("providers/tail", bytes);
    fs::create_symlink("tail", providers / "alias");
    const auto located = detail::open_file_metadata(providers / "alias");
    ASSERT_TRUE(located) << located.error().message();
    const auto canonical = fs::read_symlink(detail::descriptor_path(*located));
    ASSERT_EQ(canonical, providers / "tail");
    const auto source = authorities.open(canonical, &*located);
    ASSERT_FALSE(source);
    EXPECT_EQ(source.error().code, ErrorCode::io);
    EXPECT_NE(source.error().message.find("does not match its directory authority"),
              std::string::npos)
        << source.error().message;
}

TEST_F(MachOGraph, BoundsSelectedBytesAndUniversalTableWorkIndependently)
{
    const auto path = root_ / "entry";
    auto bytes = universal_image();
    constexpr std::uint64_t oversized = 64 * 1024 * 1024 + 1;
    put_be(bytes, 20, oversized);
    write("entry", bytes);
    std::filesystem::resize_file(path, page + oversized);
    const auto large_slice = logic_compat::macho::discover_dependencies(path, root_);
    ASSERT_FALSE(large_slice);
    EXPECT_EQ(large_slice.error().code, ErrorCode::io);
    EXPECT_EQ(large_slice.error().offset, page);
    const auto oversized_bind = logic_compat::macho::bind_graph(path, root_);
    ASSERT_FALSE(oversized_bind);
    EXPECT_EQ(oversized_bind.error().code, ErrorCode::io);
    EXPECT_EQ(oversized_bind.error().offset, page);

    constexpr unsigned count = 257;
    bytes.resize(8 + count * 20);
    put_be(bytes, 4, count);
    write("entry", bytes);
    const auto many_slices = logic_compat::macho::discover_dependencies(path, root_);
    ASSERT_FALSE(many_slices);
    EXPECT_EQ(many_slices.error().code, ErrorCode::dependency_limit);
    EXPECT_EQ(many_slices.error().offset, 4U);
}

std::vector<std::byte> symbol_provider(std::string_view symbol)
{
    auto bytes = binding_provider(false);
    const auto terminal = graph_exports + 4 + symbol.size();
    std::memcpy(bytes.data() + graph_exports + 2, symbol.data(), symbol.size());
    bytes[terminal - 2] = std::byte{0};
    bytes[terminal - 1] = static_cast<std::byte>(terminal - graph_exports);
    constexpr std::array<unsigned char, 5> export_node{3, 0, 0xa0, 0x60, 0}; // 3 * page + 32
    std::memcpy(bytes.data() + terminal, export_node.data(), export_node.size());
    put_le(bytes, first_library + dylib_command_size + 12,
           terminal + export_node.size() - graph_exports);
    return bytes;
}

TEST_F(MachOGraph, ResolvesMappedExportsAndRejectsMalformedTrie)
{
    using logic_compat::macho::bind_graph;
    constexpr std::string_view name = "_exported_data";
    auto bytes = symbol_provider(name);
    write("valid", bytes);
    const auto valid = bind_graph(root_ / "valid", root_);
    ASSERT_TRUE(valid) << valid.error().message;
    const auto found = valid->find_export(name);
    ASSERT_TRUE(found) << found.error().message;
    EXPECT_EQ(*found, reinterpret_cast<std::uintptr_t>(valid->mappings().front().host_base() +
                                                       3 * page + 32));
    const auto missing = valid->find_export("_absent");
    ASSERT_TRUE(missing);
    EXPECT_EQ(*missing, 0U);

    bytes[graph_exports + 4 + name.size()] = std::byte{0xff};
    write("malformed", bytes);
    const auto malformed = bind_graph(root_ / "malformed", root_);
    ASSERT_TRUE(malformed) << malformed.error().message;
    EXPECT_FALSE(malformed->find_export(name));
    EXPECT_FALSE(malformed->find_export(0, name));
}

TEST_F(MachOGraph, ContinuesPastAnEmptyMappedExportTrieButRejectsNonemptyDataAtOffsetZero)
{
    auto intermediate = binding_provider(false);
    graph_dependency_commands(intermediate, {"@loader_path/leaf"}, true);
    constexpr auto export_command = first_library + 48; // follows one dependency command
    put_le(intermediate, export_command + 8, 0, 8);     // dataoff = datasize = 0
    write("middle", intermediate);
    write("leaf", symbol_provider("_leaf_bias"));

    const auto bound = logic_compat::macho::bind_graph(root_ / "middle", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    const auto leaf = bound->graph().images[0].dependencies.at(0).image_index.value();
    const auto address =
        reinterpret_cast<uptr>(bound->mappings()[leaf].host_base() + 3 * page + 32);
    EXPECT_EQ(bound->find_export(0, "_leaf_bias"), address);
    EXPECT_EQ(bound->find_export("_leaf_bias"), address);

    put_le(intermediate, export_command + 12, 1);
    write("invalid", intermediate);
    const auto invalid = logic_compat::macho::bind_graph(root_ / "invalid", root_);
    ASSERT_TRUE(invalid) << invalid.error().message;
    const auto result = invalid->find_export(0, "_leaf_bias");
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::unsupported_binding);
}

TEST_F(MachOGraph, SearchesOnlyTheHandleAndItsDependencies)
{
    using namespace logic_compat::macho;
    auto entry = symbol_provider("_entry");
    graph_dependency_commands(entry, {"@loader_path/branch", "/host", "@loader_path/peer"}, true);
    write("entry", entry);
    auto branch = binding_provider(false);
    constexpr u32 weak_load = 0x80000018;
    graph_dependency_commands(branch, {"@loader_path/missing", "@loader_path/leaf"}, false,
                              weak_load);
    write("branch", branch);
    write("leaf", binding_provider(true));
    write("peer", binding_provider(true));

    u64 host_data = 0;
    const auto host_address = reinterpret_cast<uptr>(&host_data);
    const std::array symbols{HostSymbol{"_first", host_address},
                             HostSymbol{"_entry", host_address}};
    const std::array hosts{HostImage{"/host", symbols}};
    const auto bound =
        bind_graph(root_ / "entry", root_, AbsoluteInstallNames::under_provider_root, hosts);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->graph().images.size(), 5U);
    const auto& edges = bound->graph().images.front().dependencies;
    const auto branch_index = edges.at(0).image_index.value();
    const auto host_index = edges.at(1).image_index.value();
    const auto peer_index = edges.at(2).image_index.value();
    const auto leaf_index =
        bound->graph().images[branch_index].dependencies.at(1).image_index.value();
    const auto leaf_first =
        reinterpret_cast<uptr>(bound->mappings()[leaf_index].host_base() + 3 * page + 32);
    const auto peer_second =
        reinterpret_cast<uptr>(bound->mappings()[peer_index].host_base() + 3 * page + 64);

    EXPECT_EQ(bound->find_export(0, "_entry"),
              reinterpret_cast<uptr>(bound->mappings()[0].host_base() + 3 * page + 32));
    EXPECT_EQ(bound->find_export(0, "_first"), host_address);
    EXPECT_EQ(bound->find_export(0, "_second"), peer_second);
    EXPECT_EQ(bound->find_export("_first"), leaf_first); // Global discovery order is unchanged.
    EXPECT_EQ(bound->find_export(branch_index, "_first"), leaf_first);
    EXPECT_EQ(bound->find_export(branch_index, "_entry"), 0U);
    EXPECT_EQ(bound->find_export(host_index, "_entry"), host_address);
    EXPECT_EQ(bound->find_export(host_index, "_second"), 0U);
    EXPECT_EQ(bound->find_export(0, "_absent"), 0U);
    const auto invalid = bound->find_export(bound->graph().images.size(), "_first");
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code, ErrorCode::unsupported_binding);
}

TEST_F(MachOGraph, HandleSearchChecksDirectChildrenThenDescendsByBranch)
{
    auto image = binding_provider(false);
    graph_dependency_commands(image, {"@loader_path/left", "@loader_path/right"}, false);
    write("entry", image);
    graph_dependency_commands(image, {"@loader_path/middle"}, false);
    write("left", image);
    graph_dependency_commands(image, {"@loader_path/deep"}, false);
    write("middle", image);
    write("deep", binding_provider(true));
    auto right = symbol_provider("_second");
    graph_dependency_commands(right, {"@loader_path/shallow"}, true);
    write("right", right);
    write("shallow", binding_provider(true));

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    const auto& images = bound->graph().images;
    const auto left_index = images[0].dependencies.at(0).image_index.value();
    const auto right_index = images[0].dependencies.at(1).image_index.value();
    const auto middle = images[left_index].dependencies.at(0).image_index.value();
    const auto deep = images[middle].dependencies.at(0).image_index.value();
    // Strict breadth-first would find _first at shallow; depth-first would find _second at deep.
    EXPECT_EQ(bound->find_export(0, "_first"),
              reinterpret_cast<uptr>(bound->mappings()[deep].host_base() + 3 * page + 32));
    EXPECT_EQ(bound->find_export(0, "_second"),
              reinterpret_cast<uptr>(bound->mappings()[right_index].host_base() + 3 * page + 32));
}

TEST_F(MachOGraph, HandleSearchVisitsAWholeLibraryReexportAsADependency)
{
    auto image = binding_provider(false);
    graph_dependency_commands(image, {"@loader_path/umbrella", "@loader_path/direct"}, false);
    write("entry", image);
    graph_dependency_commands(image, {"@loader_path/leaf"}, true, lc_reexport_dylib);
    write("umbrella", image);
    write("leaf", binding_provider(true));
    write("direct", binding_provider(true));
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    const auto umbrella = bound->graph().images[0].dependencies.at(0).image_index.value();
    const auto direct = bound->graph().images[0].dependencies.at(1).image_index.value();
    const auto leaf = bound->graph().images[umbrella].dependencies.at(0).image_index.value();
    EXPECT_EQ(bound->find_export(0, "_first"),
              reinterpret_cast<uptr>(bound->mappings()[umbrella].host_base() + 3 * page + 32));
    EXPECT_EQ(bound->find_export(0, "_second"),
              reinterpret_cast<uptr>(bound->mappings()[direct].host_base() + 3 * page + 64));
    EXPECT_EQ(bound->find_export(umbrella, "_second"),
              reinterpret_cast<uptr>(bound->mappings()[leaf].host_base() + 3 * page + 64));
}

TEST_F(MachOGraph, BoundsFileAndHostImagesTogetherAt256)
{
    using namespace logic_compat::macho;
    constexpr auto policy = AbsoluteInstallNames::under_provider_root;
    const std::array hosts{HostImage{"/host", {}}, HostImage{"/extra-host", {}}};

    constexpr unsigned image_limit = 256;
    constexpr unsigned tree_nodes = image_limit - 1;
    const auto last_name = std::to_string(tree_nodes);

    // A shallow binary tree fits the fixture's small Mach-O headers without hitting the depth cap.
    auto leaf = binding_provider(false);
    graph_dependency_commands(leaf, {}, false);
    for (unsigned i = 1; i <= tree_nodes; ++i)
    {
        auto node = leaf;
        if (i <= tree_nodes / 2)
        {
            const auto left = "/" + std::to_string(2 * i);
            const auto right = "/" + std::to_string(2 * i + 1);
            graph_dependency_commands(node, {left, right}, false);
        }
        write(std::to_string(i).c_str(), node);
    }

    auto last = leaf;
    write("extra-file", leaf);
    for (const std::string_view target : {"/extra-file", "/host"})
    {
        graph_dependency_commands(last, {target, target}, false);
        write(last_name.c_str(), last);
        const auto bound = bind_graph(root_ / "1", root_, policy, hosts);
        ASSERT_TRUE(bound) << bound.error().message;
        const auto& images = bound->graph().images;
        ASSERT_EQ(images.size(), image_limit);
        EXPECT_EQ(images.back().host_provided, target == "/host");
        const auto& last_node = images[tree_nodes - 1];
        ASSERT_EQ(last_node.path, root_ / last_name);
        ASSERT_EQ(last_node.dependencies.size(), 2U);
        EXPECT_EQ(last_node.dependencies[0].image_index, tree_nodes);
        EXPECT_EQ(last_node.dependencies[1].image_index, tree_nodes);
    }

    for (const std::string_view extra : {"/extra-file", "/extra-host"})
    {
        graph_dependency_commands(last, {"/host", extra}, false);
        write(last_name.c_str(), last);
        const auto rejected = bind_graph(root_ / "1", root_, policy, hosts);
        ASSERT_FALSE(rejected) << extra;
        EXPECT_EQ(rejected.error().code, ErrorCode::dependency_limit);
        EXPECT_NE(rejected.error().message.find(extra), std::string::npos);
    }
}

TEST_F(MachOGraph, SnapshotsOnlyLoadedHostExports)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::bind_graph;
    using logic_compat::macho::HostImage;
    using logic_compat::macho::HostSymbol;
    auto bytes = binding_provider(false);
    graph_dependency_commands(bytes, {"/usr/lib/Loaded.dylib"}, false);
    write("entry", bytes);
    std::uint64_t host_data = 47;
    const auto address = reinterpret_cast<std::uintptr_t>(&host_data);
    constexpr std::string_view name = "_host_export_with_owned_storage";
    const auto bound = [&]
    {
        const std::string borrowed_name(name);
        const std::array loaded{HostSymbol{borrowed_name, address, sizeof(host_data)}};
        const std::array unused{HostSymbol{"_unused_host_export", address, sizeof(host_data)}};
        const std::array providers{HostImage{"/usr/lib/Loaded.dylib", loaded},
                                   HostImage{"/usr/lib/Unused.dylib", unused}};
        return bind_graph(root_ / "entry", root_, AbsoluteInstallNames::under_provider_root,
                          providers);
    }();
    ASSERT_TRUE(bound) << bound.error().message;
    const auto loaded = bound->find_export(name);
    ASSERT_TRUE(loaded) << loaded.error().message;
    EXPECT_EQ(*loaded, address);
    const auto unused = bound->find_export("_unused_host_export");
    ASSERT_TRUE(unused);
    EXPECT_EQ(*unused, 0U);
}

TEST(MachOBinding, ChargesReservedObjcImportSlotsAndOwnedNamesToOneBudget)
{
    using logic_compat::macho::BoundClassImport;
    using logic_compat::macho::BoundObjcDataImport;
    using logic_compat::macho::ObjcDataBindKind;
    using logic_compat::macho::detail::append_objc_import;

    std::vector<BoundClassImport> classes;
    std::vector<BoundObjcDataImport> data_imports;
    const BoundClassImport record{0, 0, 1, {}, 0};
    const BoundObjcDataImport data_record{0, 0, 2, {}, ObjcDataBindKind::metaclass, 0};
    constexpr std::uint64_t initial_budget = 64 * 1024;
    auto budget = initial_budget;
    const auto check_accounting = [&]
    {
        auto used =
            classes.capacity() * sizeof(record) + data_imports.capacity() * sizeof(data_record);
        for (const auto& entry : classes)
        {
            used += entry.class_name.capacity() + 1;
        }
        for (const auto& entry : data_imports)
        {
            used += entry.class_name.capacity() + 1;
        }
        EXPECT_EQ(budget, initial_budget - used);
    };
    const std::string long_name(96, 'A');
    ASSERT_TRUE(append_objc_import(data_imports, data_record, long_name, budget));
    ASSERT_TRUE(append_objc_import(classes, record, "A", budget));
    check_accounting();

    const auto full_capacity = classes.capacity();
    while (classes.size() < full_capacity)
    {
        ASSERT_TRUE(append_objc_import(classes, record, "A", budget));
    }
    check_accounting();

    std::uint64_t too_small = sizeof(record) + 1;
    EXPECT_FALSE(append_objc_import(classes, record, "A", too_small));
    EXPECT_EQ(classes.size(), full_capacity);
    EXPECT_EQ(classes.capacity(), full_capacity);
    EXPECT_EQ(too_small, sizeof(record) + 1);
    EXPECT_FALSE(append_objc_import(classes, record, long_name, too_small));

    ASSERT_TRUE(append_objc_import(classes, record, "A", budget));
    EXPECT_GT(classes.capacity(), full_capacity);
    check_accounting();

    std::vector<BoundClassImport> reserved;
    reserved.reserve(1);
    constexpr std::string_view exact_name = "SixteenByteClass";
    static_assert(exact_name.size() == 16);
    std::uint64_t exact_budget = std::string{exact_name}.capacity() + 1;
    ASSERT_TRUE(append_objc_import(reserved, record, exact_name, exact_budget));
    EXPECT_EQ(reserved.front().class_name, exact_name);
    EXPECT_EQ(exact_budget, 0U);
}

TEST_F(MachOGraph, SnapshotsOnlyExactStrongObjcDataBindsWithoutChangingTargets)
{
    using logic_compat::macho::ObjcDataBindKind;
    constexpr std::string_view class_symbol = "_OBJC_CLASS_$_Base";
    constexpr std::string_view meta_symbol = "_OBJC_METACLASS_$_Base";
    write("class", symbol_provider(class_symbol));
    write("meta", symbol_provider(meta_symbol));
    auto root = binding_provider(false);
    graph_dependency_commands(root, {"@loader_path/entry"}, false);
    write("root", root);
    auto entry = binding_image(2);
    put_le(entry, 12, 6);
    graph_dependency_commands(entry, {"@loader_path/meta", "@loader_path/class"}, false);
    constexpr auto symbols = fixup_payload + 96;
    const auto second_name = class_symbol.size() + 1;
    std::memcpy(entry.data() + symbols, class_symbol.data(), class_symbol.size() + 1);
    std::memcpy(entry.data() + symbols + second_name, meta_symbol.data(), meta_symbol.size() + 1);
    const auto payload_size = 96 + second_name + meta_symbol.size() + 1;
    put_le(entry, fixups_command + 12, payload_size);
    put_le(entry, linkedit + 48, payload_size, 8);
    put_le(entry, fixup_payload + 84, 0);
    put_le(entry, fixup_payload + 88, 1 | (second_name << 9));
    put_le(entry, fixup_payload + 92, 0);
    constexpr auto bind_bit = std::uint64_t{1} << 63;
    put_le(entry, first_fixup, bind_bit | (std::uint64_t{3} << 51), 8);
    put_le(entry, second_fixup, bind_bit | 1, 8);

    const auto check = [&](std::string_view section, unsigned size, bool expect_class,
                           bool expect_meta, unsigned class_addend, unsigned meta_addend)
    {
        SCOPED_TRACE(section);
        auto bytes = entry;
        add_section(bytes, data, image_base + 3 * page + 4, first_fixup, size, section, 0);
        put_le(bytes, text + 48, data_file_offset, 8);
        write("entry", bytes);
        const auto bound = logic_compat::macho::bind_graph(root_ / "root", root_);
        ASSERT_TRUE(bound) << bound.error().message;
        ASSERT_EQ(bound->mappings().size(), 4);
        const auto class_target =
            reinterpret_cast<std::uintptr_t>(bound->mappings()[3].host_base() + 3 * page + 32);
        const auto meta_target =
            reinterpret_cast<std::uintptr_t>(bound->mappings()[2].host_base() + 3 * page + 32);
        const auto* mapping = bound->mappings()[1].host_base();
        EXPECT_EQ(pointer_at(mapping + 3 * page + 4), class_target + class_addend);
        EXPECT_EQ(pointer_at(mapping + 3 * page + 16), meta_target + meta_addend);
        const auto& imports = bound->objc_data_imports();
        ASSERT_EQ(imports.size(),
                  static_cast<unsigned>(expect_class) + static_cast<unsigned>(expect_meta));
        if (expect_class)
        {
            EXPECT_EQ(imports.front().image_index, 1);
            EXPECT_EQ(imports.front().slot_offset, 3 * page + 4);
            EXPECT_EQ(imports.front().provider_index, 3);
            EXPECT_EQ(imports.front().class_name, "Base");
            EXPECT_EQ(imports.front().kind, ObjcDataBindKind::class_object);
            EXPECT_EQ(imports.front().target, class_target);
        }
        if (expect_meta)
        {
            EXPECT_EQ(imports.back().image_index, 1);
            EXPECT_EQ(imports.back().slot_offset, 3 * page + 16);
            EXPECT_EQ(imports.back().provider_index, 2);
            EXPECT_EQ(imports.back().class_name, "Base");
            EXPECT_EQ(imports.back().kind, ObjcDataBindKind::metaclass);
            EXPECT_EQ(imports.back().target, meta_target);
        }
        if (section == "__objc_classrefs")
        {
            ASSERT_EQ(bound->class_imports().size(), 1);
            EXPECT_EQ(bound->class_imports().front().slot_offset, 3 * page + 4);
            EXPECT_EQ(bound->class_imports().front().target, class_target);
        }
        else
        {
            EXPECT_TRUE(bound->class_imports().empty());
        }
    };
    check("__objc_data", 20, true, true, 0, 0);
    check("__objc_data", 19, true, false, 0, 0);
    check("__objc_classrefs", 20, false, false, 0, 0);
    check("__got", 20, false, false, 0, 0);
    put_le(entry, fixup_payload + 80, 2 | (1U << 8));
    check("__objc_data", 20, false, true, 0, 0);
    put_le(entry, fixup_payload + 80, 2);
    put_le(entry, fixup_payload + 84, 3);
    put_le(entry, second_fixup, bind_bit | (std::uint64_t{5} << 24) | 1, 8);
    check("__objc_data", 20, false, false, 3, 5);
    put_le(entry, fixup_payload + 84, 0);
    put_le(entry, fixup_payload + 92, static_cast<std::uint32_t>(-5));
    check("__objc_data", 20, true, false, 0, 0);
    constexpr char empty_class[] = "_OBJC_CLASS_$_";
    std::memcpy(entry.data() + symbols, empty_class, sizeof(empty_class));
    write("class", symbol_provider(empty_class));
    check("__objc_data", 20, false, false, 0, 0);
}

TEST_F(MachOGraph, SnapshotsCoalescedObjcImportsWithTheirFinalProviderAndAddress)
{
    constexpr char symbol[] = "_OBJC_CLASS_$_Base";
    auto provider = symbol_provider(symbol);
    put_le(provider, 24, 0x8000); // MH_WEAK_DEFINES
    write("provider", provider);

    const auto write_use =
        [&](const char* file, std::string_view dependency, std::string_view section)
    {
        auto bytes = classic_weak_image(WeakRecord::use, {dependency});
        constexpr auto table = fixup_payload + 16;
        std::memcpy(bytes.data() + table + 1, symbol, sizeof(symbol));
        // Use the class address itself: pointer bind to __DATA+8 with the default zero addend.
        constexpr std::array<std::uint8_t, 5> bind{0x51, 0x72, 8, 0x90, 0};
        std::memcpy(bytes.data() + table + 1 + sizeof(symbol), bind.data(), bind.size());
        put_le(bytes, fixups_command + 28, 1 + sizeof(symbol) + bind.size());
        add_section(bytes, data, image_base + weak_slot, data_file_offset + 8, 8, section, 0);
        put_le(bytes, text + 48, data_file_offset, 8);
        write(file, bytes);
    };
    write_use("entry", "@loader_path/data", "__objc_classrefs");
    write_use("data", "@loader_path/provider", "__objc_data");

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 3U);
    const auto address =
        reinterpret_cast<std::uintptr_t>(bound->mappings()[2].host_base() + weak_export);
    const auto check = [&](const auto& record, std::size_t consumer)
    {
        EXPECT_EQ(record.image_index, consumer);
        EXPECT_EQ(record.slot_offset, weak_slot);
        EXPECT_EQ(record.class_name, "Base");
        EXPECT_EQ(record.provider_index, 2U);
        EXPECT_EQ(record.target, address);
        EXPECT_EQ(pointer_at(bound->mappings()[consumer].host_base() + weak_slot), address);
    };
    ASSERT_EQ(bound->class_imports().size(), 1U);
    check(bound->class_imports().front(), 0);
    ASSERT_EQ(bound->objc_data_imports().size(), 1U);
    check(bound->objc_data_imports().front(), 1);
    EXPECT_EQ(bound->objc_data_imports().front().kind,
              logic_compat::macho::ObjcDataBindKind::class_object);
}

TEST_F(MachOGraph, BindsBothLevelsByOrdinalWithAnAlreadyDiscoveredDependency)
{
    write_images(false);
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 3);
    ASSERT_EQ(bound->graph().images[0].dependencies.size(), 2);
    const auto* entry = bound->mappings()[0].host_base();
    const auto* tail = bound->mappings()[1].host_base();
    const auto* middle = bound->mappings()[2].host_base();
    EXPECT_EQ(pointer_at(entry + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(middle + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(entry + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(tail + 3 * page + 64 + 7));
    EXPECT_EQ(pointer_at(middle + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(tail + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(middle + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(tail + 3 * page + 64));
}

TEST_F(MachOGraph, BindsThroughNestedWholeLibraryReexportsAtTheDefiningImage)
{
    write_umbrella_consumer();
    auto forwarder = binding_provider(false);
    graph_dependency_commands(forwarder, {"@loader_path/middle"}, false, lc_reexport_dylib);
    // The adjusted _first address fits only in the defining image's __DATA segment.
    put_le(forwarder, data + 32, 128, 8);
    write("umbrella", forwarder);
    graph_dependency_commands(forwarder, {"@loader_path/leaf"}, false, lc_reexport_dylib);
    write("middle", forwarder);
    write_provider_with_unmapped_trie("leaf", 29);

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 4U);
    const auto* entry = bound->mappings()[0].host_base();
    const auto* leaf = bound->mappings()[3].host_base();
    EXPECT_EQ(pointer_at(entry + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(entry + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 64));

    auto small_leaf = binding_provider(true);
    put_le(small_leaf, data + 32, 128, 8);
    write("leaf", small_leaf);
    const auto out_of_bounds = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(out_of_bounds);
    EXPECT_EQ(out_of_bounds.error().code, ErrorCode::unsupported_binding);
}

TEST_F(MachOGraph, PrefersDirectExportBeforeWholeLibraryReexport)
{
    write_umbrella_consumer();
    auto umbrella = binding_provider(false); // defines _first only
    graph_dependency_commands(umbrella, {"@loader_path/leaf"}, true, lc_reexport_dylib);
    write("umbrella", umbrella);
    write("leaf", binding_provider(true));

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 3U);
    const auto* entry = bound->mappings()[0].host_base();
    const auto* direct = bound->mappings()[1].host_base();
    const auto* leaf = bound->mappings()[2].host_base();
    EXPECT_EQ(pointer_at(entry + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(direct + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(entry + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 64));
}

TEST_F(MachOGraph, TrieLessReexportLeafDoesNotHideItsFollowingSibling)
{
    write_umbrella_consumer();
    auto image = binding_provider(false);
    graph_dependency_commands(image, {"@loader_path/empty", "@loader_path/leaf"}, false,
                              lc_reexport_dylib);
    write("umbrella", image);
    graph_dependency_commands(image, {}, false);
    write("empty", image);
    write("leaf", binding_provider(true));

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 4U);
    const auto* entry = bound->mappings()[0].host_base();
    const auto* leaf = bound->mappings()[3].host_base();
    EXPECT_EQ(pointer_at(entry + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 32 + 257 + 255));
}

TEST_F(MachOGraph, EarlierTrieSatisfiesImportsWithoutRetainingLegacySiblingTables)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::detail::GraphBinder;
    constexpr std::uint64_t budget = 4096;
    constexpr std::uint64_t leaf_trie = 512;
    write_umbrella_consumer();
    std::filesystem::resize_file(root_ / "entry", budget - leaf_trie);
    auto umbrella = binding_provider(false);
    graph_dependency_commands(umbrella, {"@loader_path/leaf", "@loader_path/legacy"}, false,
                              lc_reexport_dylib);
    write("umbrella", umbrella);
    write_provider_with_unmapped_trie("leaf", leaf_trie);

    // Replace the padded trie command with LC_SYMTAB. Probing this public _first
    // would block binding; retaining its tables would crowd out the entry slice.
    auto legacy = binding_provider(false);
    constexpr auto command = first_library + dylib_command_size;
    const auto symbol = legacy.size();
    const auto strings = symbol + 16;
    legacy.resize(strings + 512);
    put_le(legacy, linkedit + 48, legacy.size() - fixup_payload, 8);
    put_le(legacy, command, 0x02);
    put_le(legacy, command + 8, symbol);
    put_le(legacy, command + 12, 1);
    put_le(legacy, command + 16, strings);
    put_le(legacy, command + 20, legacy.size() - strings);
    put_le(legacy, symbol, 1);
    put_le(legacy, symbol + 4, 0x03, 1); // N_ABS | N_EXT
    std::memcpy(legacy.data() + strings + 1, "_first", sizeof("_first"));
    write("legacy", legacy);

    const auto bound =
        GraphBinder::bind(root_ / "entry", root_, AbsoluteInstallNames::host_paths, {}, budget);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 4U);
    const auto* entry = bound->mappings()[0].host_base();
    const auto* leaf = bound->mappings()[2].host_base();
    EXPECT_EQ(pointer_at(entry + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(entry + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 64));
}

TEST_F(MachOGraph, DirectProviderWithoutTrieOrReexportsRemainsUnsupported)
{
    write_umbrella_consumer();
    auto empty = binding_provider(false);
    graph_dependency_commands(empty, {}, false);
    write("umbrella", empty);

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::unsupported_binding);
}

TEST_F(MachOGraph, OnlyMatchingPublicLegacyDefinitionsBlockALaterReexportSibling)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::detail::GraphBinder;
    constexpr std::size_t slice_size = 3072;
    write_umbrella_consumer();
    std::filesystem::resize_file(root_ / "entry", slice_size);
    auto umbrella = binding_provider(false);
    graph_dependency_commands(umbrella, {"@loader_path/legacy", "@loader_path/leaf"}, false,
                              lc_reexport_dylib);
    write("umbrella", umbrella);
    write("leaf", binding_provider(true));

    auto legacy = binding_provider(false);
    // Replace the padded export trie command with LC_SYMTAB and one nlist_64 record.
    constexpr auto command = first_library + dylib_command_size;
    constexpr auto symbol = fixup_payload + 208;
    // The string table's leading NUL overlaps the final (zero) byte of n_value.
    constexpr auto strings = symbol + 15;
    constexpr char names[] = "\0_first\0_first_suffix";
    constexpr auto table_bytes = strings + sizeof(names) - symbol;
    constexpr auto budget = slice_size + 29 + table_bytes;
    put_le(legacy, command, 0x02);
    put_le(legacy, command + 8, symbol);
    put_le(legacy, command + 12, 1);
    put_le(legacy, command + 16, strings);
    put_le(legacy, command + 20, sizeof(names));
    std::memcpy(legacy.data() + strings, names, sizeof(names));
    // With the entry and 29-byte leaf trie live, only the legacy tables need to fit.
    legacy.resize(slice_size);

    struct Case
    {
        const char* description;
        unsigned type;
        unsigned string_index;
        bool shadows;
    };
    for (const auto& [description, type, string_index, shadows] :
         {Case{"public absolute _first", 0x03, 1, true},
          Case{"public _first_suffix", 0x03, 8, false}, Case{"undefined _first", 0x01, 1, false},
          Case{"local absolute _first", 0x02, 1, false},
          Case{"private external _first", 0x13, 1, false}, Case{"debug _first", 0x83, 1, false},
          Case{"public indirect _first", 0x0b, 1, true}})
    {
        SCOPED_TRACE(description);
        put_le(legacy, symbol, string_index);
        put_le(legacy, symbol + 4, type, 1);
        put_le(legacy, symbol + 8, type == 0x0b ? 8 : 0, 8);
        write("legacy", legacy);
        const auto bound = GraphBinder::bind(
            root_ / "entry", root_, AbsoluteInstallNames::host_paths, {}, budget, table_bytes);
        if (shadows)
        {
            ASSERT_FALSE(bound);
            EXPECT_EQ(bound.error().code, ErrorCode::unsupported_binding);
            EXPECT_NE(bound.error().message.find("legacy symbol table for _first"),
                      std::string::npos);
        }
        else
        {
            ASSERT_TRUE(bound) << bound.error().message;
            ASSERT_EQ(bound->mappings().size(), 4U);
            const auto* entry = bound->mappings()[0].host_base();
            const auto* leaf = bound->mappings()[3].host_base();
            EXPECT_EQ(pointer_at(entry + 3 * page + 4),
                      reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 32 + 257 + 255));
        }
    }
    const auto short_budget = GraphBinder::bind(
        root_ / "entry", root_, AbsoluteInstallNames::host_paths, {}, budget, table_bytes - 1);
    ASSERT_FALSE(short_budget);
    EXPECT_EQ(short_budget.error().code, ErrorCode::dependency_limit);
    EXPECT_NE(short_budget.error().message.find("legacy export reread limit"), std::string::npos);
    const auto short_live = GraphBinder::bind(
        root_ / "entry", root_, AbsoluteInstallNames::host_paths, {}, budget - 1, table_bytes);
    ASSERT_FALSE(short_live);
    EXPECT_EQ(short_live.error().code, ErrorCode::dependency_limit);
    EXPECT_NE(short_live.error().message.find("legacy tables exceed live source limit"),
              std::string::npos);
}

TEST_F(MachOGraph, ReusesVerifiedLegacyTablesAcrossImportsAndConsumers)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::HostImage;
    write_umbrella_consumer();
    std::filesystem::copy_file(root_ / "entry", root_ / "second");
    auto facade = binding_provider(false);
    graph_dependency_commands(facade, {"@loader_path/entry", "@loader_path/second"}, false);
    write("root", facade);
    graph_dependency_commands(facade, {"@loader_path/host", "@loader_path/leaf"}, false,
                              lc_reexport_dylib);
    write("tail", facade);
    write("leaf", binding_provider(true));

    auto legacy = binding_provider(false);
    constexpr auto command = first_library + dylib_command_size;
    constexpr auto symbol = fixup_payload + 208;
    constexpr auto strings = symbol + 16;
    put_le(legacy, command, 0x02);
    put_le(legacy, command + 8, symbol);
    put_le(legacy, command + 12, 1);
    put_le(legacy, command + 16, strings);
    put_le(legacy, command + 20, 1);
    write("a", legacy);

    struct Mutation
    {
        std::filesystem::path path;
        unsigned calls = 0;
    };
    Mutation mutation{root_ / "b"};
    const auto mutate = [](std::string_view, void* context) -> std::uintptr_t
    {
        auto& state = *static_cast<Mutation*>(context);
        if (++state.calls == 1)
        {
            std::fstream file(state.path, std::ios::binary | std::ios::in | std::ios::out);
            file.seekp(far_slice_offset + strings);
            file.put('x');
            file.close();
            EXPECT_TRUE(file);
        }
        return 0;
    };
    const std::array hosts{HostImage{"@loader_path/host", {}, mutate, &mutation}};
    // Both 17-byte tables must stay cached beside the active consumer and 29-byte leaf trie.
    constexpr auto cache_bytes = 2 * (16 + 1);
    const auto budget = std::filesystem::file_size(root_ / "entry") + 29 + cache_bytes;
    for (const bool mutate_before_first_read : {false, true})
    {
        mutation.calls = 0;
        write_sparse_universal(mutation.path, legacy);
        // Put the host probe before or after b, with a leaf last to resolve both imports.
        if (mutate_before_first_read)
        {
            graph_dependency_commands(facade,
                                      {"@loader_path/host", "@loader_path/b", "@loader_path/leaf"},
                                      false, lc_reexport_dylib);
            write("tail", facade);
            graph_dependency_commands(facade, {"@loader_path/a", "@loader_path/tail"}, false,
                                      lc_reexport_dylib);
        }
        else
        {
            graph_dependency_commands(facade,
                                      {"@loader_path/a", "@loader_path/b", "@loader_path/tail"},
                                      false, lc_reexport_dylib);
        }
        write("umbrella", facade);
        const auto bound = logic_compat::macho::detail::GraphBinder::bind(
            root_ / "root", root_, AbsoluteInstallNames::host_paths, hosts, budget, cache_bytes);
        if (mutate_before_first_read)
        {
            ASSERT_FALSE(bound);
            EXPECT_EQ(bound.error().code, ErrorCode::io);
            EXPECT_EQ(bound.error().offset, far_slice_offset + strings);
            EXPECT_NE(bound.error().message.find(mutation.path.string()), std::string::npos);
        }
        else
        {
            ASSERT_TRUE(bound) << bound.error().message;
            EXPECT_EQ(mutation.calls, 4U);
        }
    }
}

TEST_F(MachOGraph, OrdinaryDependencyKeepsLeafExportsPrivate)
{
    write_umbrella_consumer();
    auto umbrella = binding_provider(false);
    graph_dependency_commands(umbrella, {"@loader_path/leaf"}, true);
    write("umbrella", umbrella);
    write("leaf", binding_provider(true));

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    EXPECT_EQ(pointer_at(bound->mappings()[0].host_base() + 3 * page + 16), 0U);
}

TEST_F(MachOGraph, ProbesSharedHostOnlyOncePerImportAcrossWholeLibraryReexportDiamond)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::HostImage;
    write_umbrella_consumer();
    auto facade = binding_provider(false);
    graph_dependency_commands(facade, {"@loader_path/left", "@loader_path/right"}, false,
                              lc_reexport_dylib);
    write("umbrella", facade);
    graph_dependency_commands(facade, {"@loader_path/host"}, false, lc_reexport_dylib);
    write("left", facade);
    graph_dependency_commands(facade, {"@loader_path/host", "@loader_path/leaf"}, false,
                              lc_reexport_dylib);
    write("right", facade);
    write("leaf", binding_provider(false));

    std::vector<std::string> probes;
    const auto miss = [](std::string_view symbol, void* context) -> std::uintptr_t
    {
        static_cast<std::vector<std::string>*>(context)->emplace_back(symbol);
        return 0;
    };
    const std::array hosts{HostImage{"@loader_path/host", {}, miss, &probes}};
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_,
                                                       AbsoluteInstallNames::host_paths, hosts);
    ASSERT_TRUE(bound) << bound.error().message;
    EXPECT_EQ(std::ranges::count(probes, "_first"), 1);
    EXPECT_EQ(std::ranges::count(probes, "_second"), 1);
    ASSERT_EQ(bound->mappings().size(), 6U);
    const auto* entry = bound->mappings()[0].host_base();
    const auto* leaf = bound->mappings()[5].host_base();
    EXPECT_EQ(pointer_at(entry + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(entry + 3 * page + 16), 0U);
}

TEST_F(MachOGraph, ChargesReexportTrieUntilFinalConsumerAndReleasesItBeforeLaterSibling)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::detail::GraphBinder;
    constexpr std::uint64_t budget = 4096;
    constexpr std::uint64_t leaf_trie = 512;
    write_provider_with_unmapped_trie("leaf", leaf_trie);
    auto image = binding_provider(false);
    graph_dependency_commands(image, {"@loader_path/leaf"}, false, lc_reexport_dylib);
    write("umbrella", image);
    write_umbrella_consumer("first");
    write_umbrella_consumer("second");
    std::filesystem::resize_file(root_ / "second", budget - leaf_trie);
    graph_dependency_commands(image, {}, false);
    write("late", image);
    std::filesystem::resize_file(root_ / "late", budget);
    graph_dependency_commands(
        image, {"@loader_path/first", "@loader_path/second", "@loader_path/late"}, false);
    write("outer", image);

    const auto bind = [&]
    {
        return GraphBinder::bind(root_ / "outer", root_, AbsoluteInstallNames::host_paths, {},
                                 budget);
    };
    const auto bound = bind();
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 6U);
    const auto* first = bound->mappings()[1].host_base();
    const auto* leaf = bound->mappings()[3].host_base();
    const auto* second = bound->mappings()[4].host_base();
    for (const auto* consumer : {first, second})
    {
        EXPECT_EQ(pointer_at(consumer + 3 * page + 4),
                  reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 32 + 257 + 255));
        EXPECT_EQ(pointer_at(consumer + 3 * page + 16),
                  reinterpret_cast<std::uintptr_t>(leaf + 3 * page + 64));
    }

    std::filesystem::resize_file(root_ / "second", budget - leaf_trie + 1);
    const auto excess = bind();
    ASSERT_FALSE(excess);
    EXPECT_EQ(excess.error().code, ErrorCode::io);
    EXPECT_NE(excess.error().message.find((root_ / "second").string()), std::string::npos);
    EXPECT_NE(excess.error().message.find("graph source size limit"), std::string::npos);
}

TEST_F(MachOGraph, BindsMoreThan128MiBOfSelectedSlices)
{
    write_images(false);
    constexpr std::uint64_t mib = 1024 * 1024;
    std::filesystem::resize_file(root_ / "entry", 64 * mib);
    std::filesystem::resize_file(root_ / "tail", 48 * mib);
    std::filesystem::resize_file(root_ / "middle", 35 * mib);

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 3U);
    ASSERT_EQ(bound->inspections().size(), 3U);
    EXPECT_EQ(bound->inspections()[0].slice_size, 64 * mib);
    EXPECT_EQ(bound->inspections()[1].slice_size, 48 * mib);
    EXPECT_EQ(bound->inspections()[2].slice_size, 35 * mib);
    const auto* entry = bound->mappings()[0].host_base();
    const auto* tail = bound->mappings()[1].host_base();
    const auto* middle = bound->mappings()[2].host_base();
    EXPECT_EQ(pointer_at(entry + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(middle + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(middle + 3 * page + 16),
              reinterpret_cast<std::uintptr_t>(tail + 3 * page + 64));
}

auto five_provider_consumer() -> std::vector<std::byte>
{
    auto entry = binding_image(2);
    put_le(entry, 12, 6);
    // Move the original data bytes beyond the five load commands.
    constexpr auto relocated_data = 640U;
    std::copy_n(entry.begin() + data_file_offset, 40, entry.begin() + relocated_data);
    put_le(entry, data + 40, relocated_data, 8);
    graph_dependency_commands(
        entry,
        {"@loader_path/a", "@loader_path/b", "@loader_path/c", "@loader_path/d", "@loader_path/e"},
        false);
    put_le(entry, fixup_payload + 88, 5 | (7U << 9));
    put_le(entry, fixup_payload + 92, 0);
    return entry;
}

TEST_F(MachOGraph, ChargesRetainedProviderTriesAlongsideTheActiveSlice)
{
    // Keep five providers live: three 16 MiB tries, one almost 16 MiB
    // and one 29-byte trie. The valid trie data begins outside __LINKEDIT.
    constexpr std::uint64_t mib = 1024 * 1024;
    write_provider_with_unmapped_trie("a", 16 * mib);
    write_provider_with_unmapped_trie("b", 16 * mib);
    write_provider_with_unmapped_trie("c", 16 * mib);
    write_provider_with_unmapped_trie("d", 16 * mib - 29);
    write_provider_with_unmapped_trie("e", 29);
    write("entry", five_provider_consumer());
    std::filesystem::resize_file(root_ / "entry", 64 * mib);

    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 6U);
    EXPECT_EQ(
        pointer_at(bound->mappings()[0].host_base() + 3 * page + 16),
        reinterpret_cast<std::uintptr_t>(bound->mappings()[5].host_base() + 3 * page + 64 + 7));
    write_provider_with_unmapped_trie("e", 30);
    const auto rejected = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code, ErrorCode::io);
    EXPECT_NE(rejected.error().message.find("graph source size limit"), std::string::npos);
}

TEST_F(MachOGraph, RetainsTheValidatedSliceWhenTheTrieCopyWouldExceedTheBudget)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::detail::GraphBinder;
    for (const auto* name : {"a", "b", "c", "d"})
    {
        write_provider_with_unmapped_trie(name, 1024);
    }
    write_provider_with_unmapped_trie("e", 8192);
    constexpr std::uint64_t large_slice = 12 * 1024 + 1;
    std::filesystem::resize_file(root_ / "e", large_slice);
    write("entry", five_provider_consumer());

    // Four 1 KiB trie copies plus the retained slice leave just over 5 KiB:
    // enough for the consumer but not for copying the fifth provider's 8 KiB trie.
    constexpr std::uint64_t entry_at_cap = 5 * 1024 + 1;
    constexpr std::uint64_t budget = 4 * 1024 + large_slice + entry_at_cap;
    const auto bind = [&]
    {
        return GraphBinder::bind(root_ / "entry", root_, AbsoluteInstallNames::host_paths, {},
                                 budget);
    };
    const auto check_bind = [&]
    {
        const auto bound = bind();
        ASSERT_TRUE(bound) << bound.error().message;
        ASSERT_EQ(bound->mappings().size(), 6U);
        EXPECT_EQ(
            pointer_at(bound->mappings()[0].host_base() + 3 * page + 16),
            reinterpret_cast<std::uintptr_t>(bound->mappings()[5].host_base() + 3 * page + 64 + 7));
    };
    check_bind();
    // With no room beside the fifth slice, retaining it leaves nothing for the entry.
    const auto no_spare = GraphBinder::bind(
        root_ / "entry", root_, AbsoluteInstallNames::host_paths, {}, budget - entry_at_cap);
    ASSERT_FALSE(no_spare);
    EXPECT_EQ(no_spare.error().code, ErrorCode::io);
    EXPECT_NE(no_spare.error().message.find((root_ / "entry").string()), std::string::npos);
    std::filesystem::resize_file(root_ / "entry", entry_at_cap);
    check_bind();
    std::filesystem::resize_file(root_ / "entry", entry_at_cap + 1);
    const auto rejected = bind();
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code, ErrorCode::io);
    EXPECT_NE(rejected.error().message.find("graph source size limit"), std::string::npos);

    // A later sibling needs the entire budget after the retained slice is consumed.
    std::filesystem::resize_file(root_ / "entry", entry_at_cap);
    auto late = binding_provider(false);
    graph_dependency_commands(late, {}, false);
    write("late", late);
    std::filesystem::resize_file(root_ / "late", budget);
    auto outer = binding_provider(false);
    graph_dependency_commands(outer, {"@loader_path/entry", "@loader_path/late"}, false);
    write("outer", outer);
    const auto released =
        GraphBinder::bind(root_ / "outer", root_, AbsoluteInstallNames::host_paths, {}, budget);
    ASSERT_TRUE(released) << released.error().message;
}

TEST_F(MachOGraph, BoundsDurableInspectionMetadataAcrossImages)
{
    // These otherwise small images map only a few pages, but the dynamic
    // linker names are owned by the inspections returned with the graph.
    constexpr unsigned command_size = 44 * 1024 * 1024;
    for (const std::string name : {"a", "b", "c"})
    {
        auto bytes = binding_provider(false);
        if (name == "a")
        {
            graph_dependency_commands(bytes, {"@loader_path/b", "@loader_path/c"}, false);
        }
        else
        {
            graph_dependency_commands(bytes, {}, false);
        }
        std::uint32_t command_bytes = 0;
        std::memcpy(&command_bytes, bytes.data() + 20, sizeof(command_bytes));
        const auto command = 32 + command_bytes;
        // Put the fixups before the large string; those bytes are still part
        // of __LINKEDIT and must not double as the path terminator.
        put_le(bytes, command, 0x0e); // LC_LOAD_DYLINKER
        put_le(bytes, command + 4, command_size);
        put_le(bytes, command + 8, 1024 - command);
        put_le(bytes, 16, name == "a" ? 8 : 6);
        put_le(bytes, 20, command_bytes + command_size);
        bytes.resize(command + command_size, std::byte{'x'});
        bytes.back() = std::byte{0};
        write(name.c_str(), bytes);
    }
    const auto bound = logic_compat::macho::bind_graph(root_ / "a", root_);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::dependency_limit);
    EXPECT_NE(bound.error().message.find("graph inspection metadata"), std::string::npos);
}

TEST_F(MachOGraph, MissingWeakLibraryNullsOnlyWeakImports)
{
    using logic_compat::macho::bind_graph;
    auto entry = binding_image(2);
    put_le(entry, 12, 6);
    graph_dependency_commands(entry, {"@loader_path/optional", "@loader_path/required"}, false);
    put_le(entry, first_library, 0x80000018); // LC_LOAD_WEAK_DYLIB
    put_le(entry, fixup_payload + 88, 1 | (1U << 8) | (7U << 9));
    put_le(entry, fixup_payload + 92, 0);
    put_le(entry, second_fixup, (std::uint64_t{1} << 63) | 1, 8);
    write("entry", entry);
    write("required", binding_provider(true));

    const auto bound = bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 2);
    const auto* consumer = bound->mappings()[0].host_base();
    const auto* required = bound->mappings()[1].host_base();
    EXPECT_EQ(pointer_at(consumer + 3 * page + 4),
              reinterpret_cast<std::uintptr_t>(required + 3 * page + 32 + 257 + 255));
    EXPECT_EQ(pointer_at(consumer + 3 * page + 16), 0);

    put_le(entry, fixup_payload + 88, 1 | (7U << 9));
    write("entry", entry);
    const auto rejected = bind_graph(root_ / "entry", root_);
    ASSERT_FALSE(rejected);
    EXPECT_EQ(rejected.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(rejected.error().message.find("missing strong import _second"), std::string::npos);

    // A missing-lazy handler does not excuse an import from an absent library.
    const auto strict = bind_graph(root_ / "entry", root_,
                                   logic_compat::macho::AbsoluteInstallNames::host_paths, {},
                                   [](const logic_compat::macho::MissingLazyImport&) noexcept
                                   {
                                   });
    ASSERT_FALSE(strict);
    EXPECT_EQ(strict.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(strict.error().message.find("missing strong import _second"), std::string::npos);
}

TEST_F(MachOGraph, PlansRebasedPointersAndOffsetsInDependencyOrder)
{
    using logic_compat::macho::InitializerKind;
    write_images(false);
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    const auto& plan = bound->initializers();
    ASSERT_TRUE(plan) << plan.error().message;
    ASSERT_EQ(plan->size(), 3);
    EXPECT_EQ((*plan)[0].image_index, 1);
    EXPECT_EQ((*plan)[0].target_offset, 0x100);
    EXPECT_EQ((*plan)[0].kind, InitializerKind::function_pointer);
    EXPECT_EQ((*plan)[1].image_index, 2);
    EXPECT_EQ((*plan)[1].target_offset, 0x108);
    EXPECT_EQ((*plan)[1].kind, InitializerKind::image_offset);
    EXPECT_EQ((*plan)[2].image_index, 0);
    EXPECT_EQ((*plan)[2].target_offset, 0x110);
    EXPECT_EQ((*plan)[2].kind, InitializerKind::image_offset);
}

TEST_F(MachOGraph, ReportsMalformedInitializerTargetsAndSectionsWithoutReadingOutsideMapping)
{
    write_images(false);
    const auto check = [&](const std::vector<std::byte>& bytes, std::string_view message)
    {
        write("tail", bytes);
        const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
        ASSERT_TRUE(bound) << bound.error().message;
        ASSERT_FALSE(bound->initializers());
        EXPECT_EQ(bound->initializers().error().code, ErrorCode::malformed);
        EXPECT_NE(bound->initializers().error().message.find(message), std::string::npos);
    };
    check(graph_tail(3 * page), "executable");
    check(graph_tail(0x100 | (std::uint64_t{0x80} << 36)), "nonzero high byte");

    auto bad_layout = graph_tail(0x100);
    put_le(bad_layout, data + segment_size + 48, data_file_offset + 9);
    check(bad_layout, "file-backed segment");

    auto raw_pointer = graph_tail(0x100);
    put_le(raw_pointer, starts + 12, 0);
    check(raw_pointer, "no local chained rebase");
}

TEST_F(MachOGraph, RejectsOffsetTableInWritableDataAndOffsetsOutsideCode)
{
    auto bytes = binding_provider(true);
    const auto check = [&](std::string_view message)
    {
        write("entry", bytes);
        const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
        ASSERT_TRUE(bound) << bound.error().message;
        ASSERT_FALSE(bound->initializers());
        EXPECT_EQ(bound->initializers().error().code, ErrorCode::malformed);
        EXPECT_NE(bound->initializers().error().message.find(message), std::string::npos);
    };
    add_init_offset(bytes, 3 * page);
    check("executable");

    bytes = binding_provider(true);
    put_le(bytes, data + 60, 3);
    add_section(bytes, data, image_base + 3 * page + 4, data_file_offset + 4, 4, "__init_offsets",
                0x16);
    check("protection");
}

TEST_F(MachOGraph, ReleasesBothStagedProvidersWhenTheRootHasAMissingStrongImport)
{
    write_images(true);
    std::array<std::uintptr_t, 16> pages{};
    tracked_count = 0;
    tracked_pages = &pages;
    const auto bound = logic_compat::macho::bind_graph(root_ / "entry", root_);
    tracked_pages = nullptr;
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(bound.error().message.find("missing strong import xfirst"), std::string::npos);
    ASSERT_EQ(tracked_count, 12);
    for (std::size_t index = 0; index < tracked_count; ++index)
    {
        EXPECT_TRUE(permissions_at(pages[index]).empty());
    }

    // Chained binds carry no lazy bit, so a missing-lazy handler defers nothing.
    const auto strict = logic_compat::macho::bind_graph(
        root_ / "entry", root_, logic_compat::macho::AbsoluteInstallNames::host_paths, {},
        [](const logic_compat::macho::MissingLazyImport&) noexcept
        {
        });
    ASSERT_FALSE(strict);
    EXPECT_EQ(strict.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(strict.error().message.find("missing strong import xfirst"), std::string::npos);
}

TEST_F(MachOGraph, BoundsUnwindLookupToFileBackedCodeAndMatchingSectionOffsets)
{
    auto bytes = binding_provider(false);
    put_le(bytes, text + 40, 0, 8);
    put_le(bytes, text + 48, 640, 8);
    auto check = [&](bool has_section, bool valid)
    {
        write("entry", bytes);
        const auto graph = logic_compat::macho::bind_graph(root_ / "entry", root_);
        ASSERT_TRUE(graph) << graph.error().message;
        const auto base = reinterpret_cast<std::uintptr_t>(graph->mappings().front().host_base());
        for (const auto pc :
             {std::uintptr_t{0}, base - 1, base + 640, base + page, base + 3 * page})
        {
            const auto lookup = graph->find_unwind_sections(pc);
            ASSERT_TRUE(lookup);
            EXPECT_FALSE(*lookup);
        }
        const auto lookup = graph->find_unwind_sections(base + 639);
        if (!valid)
        {
            ASSERT_FALSE(lookup);
            EXPECT_EQ(lookup.error().code, ErrorCode::malformed);
            EXPECT_EQ(lookup.error().offset, 620U);
            return;
        }
        ASSERT_TRUE(lookup);
        ASSERT_TRUE(*lookup);
        EXPECT_TRUE((*lookup)->eh_frame.empty());
        EXPECT_EQ((*lookup)->compact_unwind.size(), has_section ? 8U : 0U);
    };
    check(false, true);
    add_section(bytes, text, image_base + 620, 620, 8, "__unwind_info", 0);
    check(true, true);
    put_le(bytes, text + segment_size + 32, image_base + 621, 8);
    check(true, false);
}

} // namespace
