// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/binding.hpp>
#include <logic_compat/macho/exports.hpp>
#include <logic_compat/macho/fixups.hpp>

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

namespace
{

using logic_compat::macho::ErrorCode;
using logic_compat::macho::inspect_fixups;
using Opcodes = std::vector<std::uint8_t>;

constexpr std::uint64_t image_base = 0x1'0000'0000;
constexpr std::uint64_t data_offset = 0x1000;
constexpr std::size_t data_file_size = 256;
constexpr std::size_t linkedit_offset = 0x2000;
constexpr std::size_t table_capacity = 0x80;
constexpr std::size_t data_segment_index = 2;

// Opcode high nibbles from the Mach-O dyld-info encoding.
constexpr std::uint8_t done = 0x00;
constexpr std::uint8_t rebase_type = 0x10;
constexpr std::uint8_t rebase_segment = 0x20;
constexpr std::uint8_t rebase_add = 0x30;
constexpr std::uint8_t rebase_add_scaled = 0x40;
constexpr std::uint8_t rebase_times = 0x50;
constexpr std::uint8_t rebase_uleb_times = 0x60;
constexpr std::uint8_t rebase_then_add = 0x70;
constexpr std::uint8_t rebase_times_skipping = 0x80;
constexpr std::uint8_t bind_ordinal = 0x10;
constexpr std::uint8_t bind_ordinal_uleb = 0x20;
constexpr std::uint8_t bind_special = 0x30;
constexpr std::uint8_t bind_symbol = 0x40;
constexpr std::uint8_t non_weak_definition = 0x08;
constexpr std::uint8_t bind_type = 0x50;
constexpr std::uint8_t bind_addend = 0x60;
constexpr std::uint8_t bind_segment = 0x70;
constexpr std::uint8_t bind_add = 0x80;
constexpr std::uint8_t bind_do = 0x90;
constexpr std::uint8_t bind_then_add = 0xa0;
constexpr std::uint8_t bind_then_add_scaled = 0xb0;
constexpr std::uint8_t bind_times_skipping = 0xc0;

Opcodes operator+(Opcodes left, const Opcodes& right)
{
    left.insert(left.end(), right.begin(), right.end());
    return left;
}

Opcodes symbol(std::uint8_t flags, std::string_view name)
{
    Opcodes bytes{static_cast<std::uint8_t>(bind_symbol | flags)};
    bytes.insert(bytes.end(), name.begin(), name.end());
    bytes.push_back(0);
    return bytes;
}

void put_le(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value,
            std::size_t width = 4)
{
    for (std::size_t index = 0; index < width; ++index)
    {
        bytes[offset + index] = static_cast<std::byte>(value >> (8 * index));
    }
}

void put_text(std::vector<std::byte>& bytes, std::size_t offset, std::string_view text)
{
    std::memcpy(bytes.data() + offset, text.data(), text.size());
}

struct DataSection
{
    std::uint64_t address;
    std::uint64_t size;
    std::uint32_t flags;
    std::string_view name = "__la_symbol_ptr";
};

constexpr std::uint32_t non_lazy_symbol_pointers = 6;
constexpr std::uint32_t lazy_symbol_pointers = 7;

// A lazy symbol pointer section covering whole __DATA slots.
constexpr DataSection lazy_pointers(std::size_t first_slot, std::size_t slots)
{
    return {image_base + data_offset + first_slot * 8, slots * 8, lazy_symbol_pointers};
}

constexpr std::uint32_t regular_section = 0;
constexpr std::uint32_t zero_fill = 1;

// Another section over whole __DATA slots.
constexpr DataSection other_section(std::string_view name, std::size_t first_slot,
                                    std::size_t slots, std::uint32_t flags = regular_section)
{
    return {image_base + data_offset + first_slot * 8, slots * 8, flags, name};
}

// A dylib with __TEXT (one page holding the header), __DATA (two pages, 256
// file-backed bytes, at most one section) and __LINKEDIT holding five
// fixed-capacity tables.
struct LegacyImage
{
    Opcodes rebase;
    Opcodes bind;
    Opcodes weak_bind;
    Opcodes lazy_bind;
    Opcodes exports;
    std::vector<std::string> dependencies;
    std::array<std::uint64_t, data_file_size / 8> data{};
    std::optional<DataSection> data_section;
    std::vector<DataSection> more_data_sections;
    std::vector<DataSection> text_sections;
    std::uint32_t flags = 0;
    bool add_chained_command = false;
    bool repeat_dyld_info = false;
    std::size_t linkedit_file_size = 5 * table_capacity;

    [[nodiscard]] std::vector<std::byte> build() const
    {
        std::vector<std::byte> bytes(linkedit_offset + 5 * table_capacity);
        std::size_t command = 32;
        std::uint32_t count = 0;
        const auto segment = [&](std::string_view name, std::uint64_t address, std::uint64_t size,
                                 std::uint64_t file_offset, std::uint64_t file_size,
                                 unsigned protection)
        {
            put_le(bytes, command, 0x19);
            put_le(bytes, command + 4, 72);
            put_text(bytes, command + 8, name);
            put_le(bytes, command + 24, address, 8);
            put_le(bytes, command + 32, size, 8);
            put_le(bytes, command + 40, file_offset, 8);
            put_le(bytes, command + 48, file_size, 8);
            put_le(bytes, command + 56, protection);
            put_le(bytes, command + 60, protection);
            command += 72;
            ++count;
        };
        const auto dylib = [&](std::uint32_t kind, std::string_view path)
        {
            const auto size = 24 + (path.size() + 8) / 8 * 8;
            put_le(bytes, command, kind);
            put_le(bytes, command + 4, size);
            put_le(bytes, command + 8, 24);
            put_text(bytes, command + 24, path);
            command += size;
            ++count;
        };
        // Appends sections to the segment command just written.
        const auto sections = [&](std::string_view owner, std::span<const DataSection> list)
        {
            put_le(bytes, command - 72 + 4, 72 + 80 * list.size());
            put_le(bytes, command - 72 + 64, list.size());
            for (const auto& section : list)
            {
                put_text(bytes, command, section.name);
                put_text(bytes, command + 16, owner);
                put_le(bytes, command + 32, section.address, 8);
                put_le(bytes, command + 40, section.size, 8);
                put_le(bytes, command + 48, data_offset);
                put_le(bytes, command + 64, section.flags);
                command += 80;
            }
        };
        segment("__PAGEZERO", 0, image_base, 0, 0, 0);
        segment("__TEXT", image_base, 0x1000, 0, 0x1000, 5);
        sections("__TEXT", text_sections);
        segment("__DATA", image_base + data_offset, 0x2000, data_offset, data_file_size, 3);
        auto data_sections = more_data_sections;
        if (data_section)
        {
            data_sections.insert(data_sections.begin(), *data_section);
        }
        sections("__DATA", data_sections);
        segment("__LINKEDIT", image_base + 0x3000, 0x1000, linkedit_offset, linkedit_file_size, 1);
        dylib(0x0d, "@loader_path/self");
        for (const auto& dependency : dependencies)
        {
            dylib(0x0c, dependency);
        }
        put_le(bytes, command, 0x80000022);
        put_le(bytes, command + 4, 48);
        const std::array tables{&rebase, &bind, &weak_bind, &lazy_bind, &exports};
        for (std::size_t index = 0; index < tables.size(); ++index)
        {
            const auto offset = linkedit_offset + index * table_capacity;
            EXPECT_LE(tables[index]->size(), table_capacity);
            put_le(bytes, command + 8 + index * 8, tables[index]->empty() ? 0 : offset);
            put_le(bytes, command + 12 + index * 8, tables[index]->size());
            std::ranges::copy(*tables[index],
                              reinterpret_cast<std::uint8_t*>(bytes.data() + offset));
        }
        command += 48;
        ++count;
        if (repeat_dyld_info)
        {
            std::memcpy(bytes.data() + command, bytes.data() + command - 48, 48);
            command += 48;
            ++count;
        }
        if (add_chained_command)
        {
            put_le(bytes, command, 0x80000034);
            put_le(bytes, command + 4, 16);
            put_le(bytes, command + 8, linkedit_offset);
            command += 16;
            ++count;
        }
        put_le(bytes, 0, 0xfeedfacf);
        put_le(bytes, 4, 0x01000007);
        put_le(bytes, 8, 3);
        put_le(bytes, 12, 6);
        put_le(bytes, 16, count);
        put_le(bytes, 20, command - 32);
        put_le(bytes, 24, flags);
        for (std::size_t index = 0; index < data.size(); ++index)
        {
            put_le(bytes, data_offset + index * 8, data[index], 8);
        }
        return bytes;
    }
};

LegacyImage rebasing_image()
{
    LegacyImage image;
    image.data.fill(image_base + 0x10);
    return image;
}

const Opcodes rebase_prefix{rebase_type | 1, rebase_segment | data_segment_index, 0};
const Opcodes bind_prefix =
    Opcodes{bind_type | 1, bind_segment | data_segment_index, 0, bind_ordinal | 1} +
    symbol(0, "_first");

TEST(MachODyldInfo, DecodesEveryRebaseOpcodeAndReadsTargetsFromTheSlots)
{
    auto image = rebasing_image();
    image.data[4] = image_base + data_offset + 0x1fff;
    image.data[10] = image_base;
    image.rebase = rebase_prefix + Opcodes{rebase_times | 2, rebase_add, 16, rebase_uleb_times, 1,
                                           rebase_add_scaled | 1, rebase_then_add, 8,
                                           rebase_times_skipping, 2, 8, done,
                                           // Ignored after the terminator.
                                           rebase_times | 15};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    EXPECT_TRUE(fixups->binds.empty());
    ASSERT_EQ(fixups->rebases.size(), 6);
    const std::array<std::uint64_t, 6> slots{0, 1, 4, 6, 8, 10};
    for (std::size_t index = 0; index < slots.size(); ++index)
    {
        EXPECT_EQ(fixups->rebases[index].location, data_offset + slots[index] * 8);
        EXPECT_EQ(fixups->rebases[index].target, image.data[slots[index]] - image_base);
    }
}

TEST(MachODyldInfo, DecodesBindOpcodesWithWrappingOffsetsAndDeduplicatesImports)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a", "@loader_path/b"};
    image.bind =
        bind_prefix + Opcodes{bind_do, bind_ordinal_uleb, 2} + symbol(1, "_second") +
        Opcodes{bind_addend, 0x7d, // -3
                bind_then_add, 8, bind_then_add_scaled | 1,
                // Adding 2^64 - 8 moves back from slot 5 to slot 4.
                bind_add, 0xf8, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01,
                bind_times_skipping, 2, 8, bind_special | 0xf, bind_addend, 0, bind_do, done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->imports.size(), 3);
    EXPECT_EQ(fixups->imports[0].symbol, "_first");
    EXPECT_EQ(fixups->imports[0].library_ordinal, 1);
    EXPECT_FALSE(fixups->imports[0].weak_import);
    EXPECT_EQ(fixups->imports[1].symbol, "_second");
    EXPECT_EQ(fixups->imports[1].library_ordinal, 2);
    EXPECT_TRUE(fixups->imports[1].weak_import);
    EXPECT_EQ(fixups->imports[1].addend, -3);
    EXPECT_EQ(fixups->imports[2].library_ordinal, -1);
    EXPECT_EQ(fixups->imports[2].addend, 0);
    const std::array<std::pair<std::uint64_t, std::uint32_t>, 6> expected{
        {{0, 0}, {1, 1}, {3, 1}, {4, 1}, {6, 1}, {8, 2}}};
    ASSERT_EQ(fixups->binds.size(), expected.size());
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        EXPECT_EQ(fixups->binds[index].location, data_offset + expected[index].first * 8);
        EXPECT_EQ(fixups->binds[index].import_index, expected[index].second);
        EXPECT_EQ(fixups->binds[index].inline_addend, 0);
    }
}

TEST(MachODyldInfo, LazyEntriesContinuePastTerminatorsAndReplaceTheirRebase)
{
    auto image = rebasing_image();
    image.dependencies = {"@loader_path/a"};
    image.rebase = rebase_prefix + Opcodes{rebase_times | 3, done};
    image.lazy_bind = Opcodes{bind_segment | data_segment_index, 8, bind_ordinal | 1} +
                      symbol(0, "_lazy") +
                      Opcodes{bind_do, done, bind_segment | data_segment_index, 16, bind_special} +
                      symbol(1, "_self") + Opcodes{bind_do, done, done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->rebases.size(), 1);
    EXPECT_EQ(fixups->rebases[0].location, data_offset);
    ASSERT_EQ(fixups->binds.size(), 2);
    EXPECT_EQ(fixups->binds[0].location, data_offset + 8);
    EXPECT_EQ(fixups->imports[fixups->binds[0].import_index].symbol, "_lazy");
    EXPECT_EQ(fixups->binds[1].location, data_offset + 16);
    EXPECT_EQ(fixups->imports[fixups->binds[1].import_index].library_ordinal, 0);
    EXPECT_TRUE(fixups->imports[fixups->binds[1].import_index].weak_import);
}

// One lazy bind of _lazy per listed __DATA byte offset below 128.
Opcodes lazy_binds(std::initializer_list<std::uint8_t> offsets)
{
    Opcodes table;
    for (const auto offset : offsets)
    {
        table = table + Opcodes{bind_segment | data_segment_index, offset, bind_ordinal | 1} +
                symbol(0, "_lazy") + Opcodes{bind_do, done};
    }
    return table;
}

TEST(MachODyldInfo, MarksOnlyLazyStreamSlotsInsideALazyPointerSection)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    image.data_section = lazy_pointers(2, 2);
    // Slot 1 ends where the section begins and slot 4 begins where it ends.
    image.lazy_bind = lazy_binds({8, 16, 24, 32});
    image.bind = Opcodes{bind_type | 1, bind_segment | data_segment_index, 40, bind_ordinal | 1} +
                 symbol(0, "_lazy") + Opcodes{bind_do, done};
    auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->imports.size(), 1);
    ASSERT_EQ(fixups->binds.size(), 5);
    const std::array expected{false, true, true, false, false};
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        EXPECT_EQ(fixups->binds[index].location, data_offset + 8 + index * 8);
        EXPECT_EQ(fixups->binds[index].lazy, expected[index]) << index;
    }

    // Slots straddling either end of the section are not lazy pointers.
    image.bind.clear();
    image.lazy_bind = lazy_binds({12, 28});
    fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->binds.size(), 2);
    EXPECT_FALSE(fixups->binds[0].lazy);
    EXPECT_FALSE(fixups->binds[1].lazy);
}

TEST(MachODyldInfo, LazyStreamSlotsNeedALazyPointerSectionOfTheirOwnSegment)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    image.lazy_bind = lazy_binds({0, 120});
    const auto lazy = [&]
    {
        const auto fixups = inspect_fixups(image.build());
        EXPECT_TRUE(fixups) << fixups.error().message;
        return fixups && fixups->binds.size() == 2
                   ? std::pair{fixups->binds[0].lazy, fixups->binds[1].lazy}
                   : std::pair{true, true};
    };
    EXPECT_EQ(lazy(), std::pair(false, false));
    image.data_section = lazy_pointers(0, 16);
    EXPECT_EQ(lazy(), std::pair(true, true));
    image.data_section->flags = non_lazy_symbol_pointers;
    EXPECT_EQ(lazy(), std::pair(false, false));
    // Attribute bits above the section type do not change it.
    image.data_section->flags = 0x8000'0000 | lazy_symbol_pointers;
    EXPECT_EQ(lazy(), std::pair(true, true));
    // An extent wrapping the address space covers no slot.
    image.data_section = DataSection{~std::uint64_t{0} - 7, 16, lazy_symbol_pointers};
    EXPECT_EQ(lazy(), std::pair(false, false));
    image.data_section = DataSection{0, data_file_size, lazy_symbol_pointers};
    EXPECT_EQ(lazy(), std::pair(false, false));
}

// Whether lazy binds of slots 0 to 3 are marked lazy.
std::array<bool, 4> lazy_slots(const LegacyImage& image)
{
    std::array<bool, 4> lazy{};
    const auto fixups = inspect_fixups(image.build());
    EXPECT_TRUE(fixups) << fixups.error().message;
    if (fixups && fixups->binds.size() == lazy.size())
    {
        std::ranges::transform(fixups->binds, lazy.begin(),
                               &logic_compat::macho::ChainedBind::lazy);
    }
    else
    {
        ADD_FAILURE() << "expected four binds";
    }
    return lazy;
}

TEST(MachODyldInfo, OnlyASectionNamedForLazyPointersMarksItsSlotsLazy)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    image.lazy_bind = lazy_binds({0, 8, 16, 24});
    const std::array yes{true, true, true, true};
    const std::array no{false, false, false, false};
    image.data_section = lazy_pointers(0, 4);
    EXPECT_EQ(lazy_slots(image), yes);
    // The loader reads these as data; a lazy pointer type does not make them call-only.
    for (const std::string_view name :
         {"__objc_classrefs", "__objc_data", "__objc_superrefs", "__got", "__nl_symbol_ptr",
          "__data", "__la_symbol_pt", "__la_symbol_ptrs", "__LA_SYMBOL_PTR", ""})
    {
        image.data_section->name = name;
        EXPECT_EQ(lazy_slots(image), no) << name;
    }
    // A section header of another segment cannot vouch for these slots.
    image.data_section.reset();
    image.text_sections = {lazy_pointers(0, 4)};
    EXPECT_EQ(lazy_slots(image), no);
}

TEST(MachODyldInfo, ALazyPointerSectionSharingAnAddressMarksNoSlotLazy)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    image.lazy_bind = lazy_binds({0, 8, 16, 24});
    image.data_section = lazy_pointers(0, 4);
    const std::array yes{true, true, true, true};
    const std::array no{false, false, false, false};
    const auto address = image.data_section->address;
    struct Case
    {
        const char* name;
        DataSection other;
        bool in_text;
        std::array<bool, 4> expected;
    };
    const std::array cases{
        Case{"class references over one slot", other_section("__objc_classrefs", 1, 1), false, no},
        Case{"class references over the last byte",
             {address + 31, 1, 0, "__objc_classrefs"},
             false,
             no},
        Case{"section ending inside the first slot", {address - 8, 9, 0, "__data"}, false, no},
        Case{"enclosing section", {address - 8, 64, 0, "__data"}, false, no},
        Case{"zero-fill section with a wrapping extent",
             {address - 8, ~std::uint64_t{0}, zero_fill, "__bss"},
             false,
             no},
        Case{"a second lazy pointer section at the same address", lazy_pointers(0, 4), false, no},
        Case{"a second lazy pointer section over one slot", lazy_pointers(3, 1), false, no},
        Case{"section of another segment", other_section("__objc_classrefs", 2, 1), true, no},
        Case{"section ending where the slots begin", {address - 8, 8, 0, "__data"}, false, yes},
        Case{"section beginning where the slots end", other_section("__objc_classrefs", 4, 4),
             false, yes},
        Case{"empty section inside the slots", other_section("__objc_classrefs", 1, 0), false, yes},
        Case{"empty section of another segment", other_section("__objc_classrefs", 1, 0), true,
             yes},
    };
    for (const auto& entry : cases)
    {
        auto changed = image;
        (entry.in_text ? changed.text_sections : changed.more_data_sections) = {entry.other};
        EXPECT_EQ(lazy_slots(changed), entry.expected) << entry.name;
        // The order of the section headers does not matter.
        if (!entry.in_text)
        {
            changed.data_section = entry.other;
            changed.more_data_sections = {*image.data_section};
            EXPECT_EQ(lazy_slots(changed), entry.expected) << entry.name << ", listed first";
        }
    }
}

TEST(MachODyldInfo, ClassifiesEverySlotAmongManyUnorderedSections)
{
    constexpr std::size_t slots = data_file_size / 8;
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    // One section per slot, listed from the last slot to the first: every third is a lazy
    // pointer section, the others are data.
    for (std::size_t slot = slots; slot-- > 0;)
    {
        image.more_data_sections.push_back(slot % 3 == 0 ? lazy_pointers(slot, 1)
                                                         : other_section("__got", slot, 1));
    }
    image.lazy_bind = Opcodes{bind_segment | data_segment_index, 0, bind_ordinal | 1} +
                      symbol(0, "_lazy") + Opcodes(slots, bind_do);
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->binds.size(), slots);
    for (std::size_t slot = 0; slot < slots; ++slot)
    {
        EXPECT_EQ(fixups->binds[slot].location, data_offset + slot * 8);
        EXPECT_EQ(fixups->binds[slot].lazy, slot % 3 == 0) << slot;
    }
}

// A dylib whose __DATA has one lazy pointer section per slot and whose lazy table binds
// the last slot the given number of times.
std::vector<std::byte> many_lazy_sections(std::size_t sections, std::size_t binds)
{
    constexpr std::size_t page = 0x1000;
    const auto pages = [](std::size_t size)
    {
        return (size + page - 1) / page * page;
    };
    const std::size_t command_bytes = 4 * 72 + sections * 80 + 2 * 32 + 48;
    const std::size_t text_size = pages(32 + command_bytes);
    const std::size_t data_size = pages(sections * 8);
    Opcodes last_slot{bind_segment | data_segment_index};
    auto offset = (sections - 1) * 8;
    do
    {
        const auto low = offset & 0x7f;
        offset >>= 7;
        last_slot.push_back(static_cast<std::uint8_t>(offset != 0 ? low | 0x80 : low));
    } while (offset != 0);
    last_slot.push_back(bind_do);
    Opcodes table = Opcodes{bind_ordinal | 1} + symbol(0, "_lazy");
    for (std::size_t bind = 0; bind < binds; ++bind)
    {
        table.insert(table.end(), last_slot.begin(), last_slot.end());
    }

    std::vector<std::byte> bytes(text_size + data_size + table.size());
    std::size_t command = 32;
    const auto segment = [&](std::string_view name, std::uint64_t address, std::uint64_t size,
                             std::uint64_t file_offset, std::uint64_t file_size,
                             unsigned protection, std::size_t section_count)
    {
        put_le(bytes, command, 0x19);
        put_le(bytes, command + 4, 72 + 80 * section_count);
        put_text(bytes, command + 8, name);
        put_le(bytes, command + 24, address, 8);
        put_le(bytes, command + 32, size, 8);
        put_le(bytes, command + 40, file_offset, 8);
        put_le(bytes, command + 48, file_size, 8);
        put_le(bytes, command + 56, protection);
        put_le(bytes, command + 60, protection);
        put_le(bytes, command + 64, section_count);
        command += 72;
    };
    segment("__PAGEZERO", 0, image_base, 0, 0, 0, 0);
    segment("__TEXT", image_base, text_size, 0, text_size, 5, 0);
    segment("__DATA", image_base + text_size, data_size, text_size, data_size, 3, sections);
    for (std::size_t index = 0; index < sections; ++index)
    {
        put_text(bytes, command, "__la_symbol_ptr");
        put_text(bytes, command + 16, "__DATA");
        put_le(bytes, command + 32, image_base + text_size + index * 8, 8);
        put_le(bytes, command + 40, 8, 8);
        put_le(bytes, command + 48, text_size + index * 8);
        put_le(bytes, command + 64, lazy_symbol_pointers);
        command += 80;
    }
    segment("__LINKEDIT", image_base + text_size + data_size, pages(table.size()),
            text_size + data_size, table.size(), 1, 0);
    for (const std::uint32_t kind : {0x0d, 0x0c})
    {
        put_le(bytes, command, kind);
        put_le(bytes, command + 4, 32);
        put_le(bytes, command + 8, 24);
        bytes[command + 24] = std::byte{'a'};
        command += 32;
    }
    put_le(bytes, command, 0x80000022);
    put_le(bytes, command + 4, 48);
    put_le(bytes, command + 32, text_size + data_size);
    put_le(bytes, command + 36, table.size());
    command += 48;
    put_le(bytes, 0, 0xfeedfacf);
    put_le(bytes, 4, 0x01000007);
    put_le(bytes, 8, 3);
    put_le(bytes, 12, 6);
    put_le(bytes, 16, 7);
    put_le(bytes, 20, command - 32);
    std::ranges::copy(table, reinterpret_cast<std::uint8_t*>(bytes.data()) + text_size + data_size);
    return bytes;
}

// Processor time is compared between two images that differ only in their section count, so
// machine speed and instrumentation cancel out. Scanning the sections for each bind made
// the larger image over a hundred times slower.
TEST(MachODyldInfo, ClassifyingALazyBindDoesNotScanEverySection)
{
    constexpr std::size_t binds = std::size_t{1} << 17;
    const auto seconds = [](std::size_t sections)
    {
        const auto bytes = many_lazy_sections(sections, binds);
        double best = 0;
        for (int run = 0; run < 3; ++run)
        {
            const auto start = std::clock();
            const auto fixups = inspect_fixups(bytes);
            const auto elapsed = static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC;
            best = run == 0 ? elapsed : std::min(best, elapsed);
            EXPECT_TRUE(fixups) << fixups.error().message;
            if (fixups)
            {
                EXPECT_EQ(fixups->binds.size(), 1);
                EXPECT_TRUE(!fixups->binds.empty() && fixups->binds[0].lazy);
                EXPECT_TRUE(!fixups->binds.empty() &&
                            fixups->binds[0].location % 0x1000 == (sections - 1) * 8 % 0x1000);
            }
        }
        return best;
    };
    const auto one = seconds(1);
    const auto many = seconds(16384);
    RecordProperty("one_section_seconds", std::to_string(one));
    RecordProperty("many_sections_seconds", std::to_string(many));
    EXPECT_LT(many, 16 * one + 0.05) << one << " s with one section, " << many << " s with 16384";
}

TEST(MachODyldInfo, WeakDefinitionMarkerNeedsNoPointerStateAndEmitsNoFixup)
{
    LegacyImage image;
    image.weak_bind = symbol(non_weak_definition, "_override") + Opcodes{done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->strong_definition_markers.size(), 1);
    EXPECT_EQ(fixups->strong_definition_markers.front(), "_override");
    EXPECT_TRUE(fixups->imports.empty());
    EXPECT_TRUE(fixups->binds.empty());
    EXPECT_TRUE(fixups->rebases.empty());
}

TEST(MachODyldInfo, WeakUsesBindByWeakLookupAndReplaceOnlyTheMatchingRebase)
{
    auto image = rebasing_image();
    image.rebase = rebase_prefix + Opcodes{rebase_times | 2, done};
    image.weak_bind = symbol(non_weak_definition, "_override") + symbol(0, "_replaceable") +
                      Opcodes{bind_type | 1, bind_segment | data_segment_index, 8} +
                      Opcodes{bind_addend, 0x7c, bind_do, bind_do, done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->strong_definition_markers.size(), 1);
    EXPECT_EQ(fixups->strong_definition_markers.front(), "_override");
    ASSERT_EQ(fixups->binds.size(), 2);
    EXPECT_EQ(fixups->binds[0].location, data_offset + 8);
    EXPECT_EQ(fixups->binds[1].location, data_offset + 16);
    EXPECT_EQ(fixups->binds[0].inline_addend, 0);
    EXPECT_EQ(fixups->binds[1].inline_addend, 0);
    const auto index = fixups->binds[0].import_index;
    EXPECT_EQ(fixups->binds[1].import_index, index);
    ASSERT_LT(index, fixups->imports.size());
    const auto& import = fixups->imports[index];
    EXPECT_EQ(import.symbol, "_replaceable");
    EXPECT_EQ(import.library_ordinal, -3);
    EXPECT_FALSE(import.weak_import);
    EXPECT_TRUE(import.coalesced);
    EXPECT_EQ(import.addend, -4);
    ASSERT_EQ(fixups->rebases.size(), 1);
    EXPECT_EQ(fixups->rebases[0].location, data_offset);
    EXPECT_EQ(fixups->rebases[0].target, image.data[0] - image_base);
}

TEST(MachODyldInfo, DistinguishesSlotlessWeakDeclarationsFromExplicitWeakLookupImports)
{
    LegacyImage image;
    image.bind = Opcodes{bind_special | 0xd, bind_type | 1, bind_segment | data_segment_index, 0} +
                 symbol(0, "_replaceable") + Opcodes{bind_do, done};
    image.weak_bind = symbol(0, "_replaceable") + Opcodes{done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    EXPECT_TRUE(fixups->strong_definition_markers.empty());
    ASSERT_EQ(fixups->binds.size(), 1);
    ASSERT_EQ(fixups->imports.size(), 2);
    ASSERT_LT(fixups->binds[0].import_index, fixups->imports.size());
    EXPECT_FALSE(fixups->imports[fixups->binds[0].import_index].coalesced);
    for (const auto& import : fixups->imports)
    {
        EXPECT_EQ(import.library_ordinal, -3);
        EXPECT_EQ(import.symbol, "_replaceable");
    }
    EXPECT_NE(fixups->imports[0].coalesced, fixups->imports[1].coalesced);
}

TEST(MachODyldInfo, RejectsMalformedWeakBindOpcodesAtTheirTableOffset)
{
    const std::array invalid_opcodes{
        Opcodes{bind_ordinal | 1}, Opcodes{bind_ordinal_uleb, 1}, Opcodes{bind_special | 0xd},
        Opcodes{bind_symbol | non_weak_definition, 'x'},
        Opcodes{bind_segment | data_segment_index, 0x80}, Opcodes{bind_addend, 0x80},
        // 2^63 cannot be represented by a signed 64-bit addend.
        Opcodes{bind_addend, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x01}};
    const auto marker = symbol(non_weak_definition, "_override");
    for (const auto& invalid : invalid_opcodes)
    {
        SCOPED_TRACE(static_cast<unsigned>(invalid.front()));
        LegacyImage image;
        image.dependencies = {"@loader_path/a"};
        image.weak_bind = marker + invalid;
        const auto fixups = inspect_fixups(image.build());
        ASSERT_FALSE(fixups);
        EXPECT_EQ(fixups.error().code, ErrorCode::malformed) << fixups.error().message;
        EXPECT_EQ(fixups.error().offset, linkedit_offset + 2 * table_capacity + marker.size());
    }
}

TEST(MachODyldInfo, RejectsWeakUsesOverlappingOtherFixups)
{
    auto image = rebasing_image();
    image.dependencies = {"@loader_path/a"};
    image.rebase = rebase_prefix + Opcodes{rebase_times | 1, done};
    image.bind = bind_prefix + Opcodes{bind_add, 16, bind_do, done};
    // Partial overlap with the rebase, partial overlap with the bind, and a conflicting exact bind.
    for (const auto offset : std::array<std::uint8_t, 3>{4, 12, 16})
    {
        SCOPED_TRACE(static_cast<unsigned>(offset));
        image.weak_bind =
            symbol(0, "_other") +
            Opcodes{bind_type | 1, bind_segment | data_segment_index, offset, bind_do, done};
        const auto fixups = inspect_fixups(image.build());
        ASSERT_FALSE(fixups);
        EXPECT_EQ(fixups.error().code, ErrorCode::malformed) << fixups.error().message;
    }
}

// Binds the current slot, steps back over it and binds it again, as ld64 encoded the
// operator new and delete slots of the pinned libc++.1.dylib in both of its bind streams.
const Opcodes bind_twice{bind_then_add, 0xf8, 0xff, 0xff, 0xff, 0xff,
                         0xff,          0xff, 0xff, 0xff, 0x01, bind_do};
const Opcodes weak_prefix =
    symbol(0, "_first") + Opcodes{bind_type | 1, bind_segment | data_segment_index, 0};

TEST(MachODyldInfo, KeepsTheWeakBindOfASlotBoundTwiceInBothStreams)
{
    auto image = rebasing_image();
    image.dependencies = {"@loader_path/a"};
    image.rebase = rebase_prefix + Opcodes{rebase_times | 3, done};
    image.bind = bind_prefix + bind_twice + symbol(0, "_second") + Opcodes{bind_addend, 3} +
                 bind_twice + Opcodes{done};
    image.weak_bind = weak_prefix + bind_twice + symbol(0, "_second") + Opcodes{bind_addend, 3} +
                      bind_twice + Opcodes{done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->binds.size(), 2);
    const std::array<std::pair<std::string_view, std::int64_t>, 2> expected{
        {{"_first", 0}, {"_second", 3}}};
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        EXPECT_EQ(fixups->binds[index].location, data_offset + index * 8);
        EXPECT_FALSE(fixups->binds[index].lazy);
        ASSERT_LT(fixups->binds[index].import_index, fixups->imports.size());
        const auto& import = fixups->imports[fixups->binds[index].import_index];
        EXPECT_TRUE(import.coalesced);
        EXPECT_EQ(import.library_ordinal, -3);
        EXPECT_EQ(import.symbol, expected[index].first);
        EXPECT_EQ(import.addend, expected[index].second);
    }
    // The replaced ordinary imports are still reported, so binding still has to resolve them.
    ASSERT_EQ(fixups->imports.size(), 4);
    EXPECT_EQ(std::ranges::count(fixups->imports, 1,
                                 &logic_compat::macho::ChainedImport::library_ordinal),
              2);
    ASSERT_EQ(fixups->rebases.size(), 1);
    EXPECT_EQ(fixups->rebases[0].location, data_offset + 16);
}

TEST(MachODyldInfo, CollapsesARepeatedBindWithinOneStream)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    image.data_section = lazy_pointers(2, 1);
    // 2^64 - 8 as the skip binds slot 0 three times before a single bind of slot 1.
    image.bind = bind_prefix + Opcodes{bind_times_skipping,
                                       3,
                                       0xf8,
                                       0xff,
                                       0xff,
                                       0xff,
                                       0xff,
                                       0xff,
                                       0xff,
                                       0xff,
                                       0xff,
                                       0x01,
                                       bind_add,
                                       8,
                                       bind_do,
                                       done};
    image.lazy_bind = lazy_binds({16, 16});
    image.weak_bind = symbol(0, "_coalesced") +
                      Opcodes{bind_type | 1, bind_segment | data_segment_index, 24} + bind_twice +
                      Opcodes{done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->binds.size(), 4);
    const std::array<std::string_view, 4> symbols{"_first", "_first", "_lazy", "_coalesced"};
    for (std::size_t index = 0; index < symbols.size(); ++index)
    {
        EXPECT_EQ(fixups->binds[index].location, data_offset + index * 8);
        EXPECT_EQ(fixups->binds[index].lazy, index == 2);
        EXPECT_EQ(fixups->imports[fixups->binds[index].import_index].symbol, symbols[index]);
    }
    EXPECT_EQ(fixups->binds[0].import_index, fixups->binds[1].import_index);
    EXPECT_EQ(fixups->imports.size(), 3);
}

TEST(MachODyldInfo, AWeakBindReplacesALazyBindOfTheSameSymbol)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    image.data_section = lazy_pointers(0, 1);
    image.lazy_bind = lazy_binds({0});
    image.weak_bind = symbol(0, "_lazy") +
                      Opcodes{bind_type | 1, bind_segment | data_segment_index, 0, bind_do, done};
    const auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->binds.size(), 1);
    EXPECT_FALSE(fixups->binds[0].lazy);
    EXPECT_TRUE(fixups->imports[fixups->binds[0].import_index].coalesced);
    EXPECT_EQ(fixups->imports.size(), 2);
}

TEST(MachODyldInfo, RepeatedWritesOfOneSlotCountTowardTheFixupLimit)
{
    LegacyImage image;
    image.dependencies = {"@loader_path/a"};
    // 2^20 binds of slot 0 reach the limit; each uses a skip of 2^64 - 8.
    const Opcodes skip_back{0xf8, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01};
    image.bind = bind_prefix + Opcodes{bind_times_skipping, 0x80, 0x80, 0x40} + skip_back;
    auto fixups = inspect_fixups(image.build());
    ASSERT_TRUE(fixups) << fixups.error().message;
    ASSERT_EQ(fixups->binds.size(), 1);
    EXPECT_EQ(fixups->binds[0].location, data_offset);
    EXPECT_EQ(fixups->imports.size(), 1);

    image.weak_bind = weak_prefix + Opcodes{bind_do, done};
    fixups = inspect_fixups(image.build());
    ASSERT_FALSE(fixups);
    EXPECT_EQ(fixups.error().code, ErrorCode::unsupported_fixups) << fixups.error().message;
    EXPECT_NE(fixups.error().message.find("fixup count exceeds limit"), std::string::npos)
        << fixups.error().message;
}

std::size_t command_offset(const std::vector<std::byte>& bytes, std::uint32_t id)
{
    std::size_t offset = 32;
    for (;;)
    {
        std::uint32_t header[2];
        std::memcpy(header, bytes.data() + offset, sizeof(header));
        if (header[0] == id)
        {
            return offset;
        }
        offset += header[1];
    }
}

TEST(MachODyldInfo, InspectorReportsTheTablesAndValidatesTheCommand)
{
    using logic_compat::macho::inspect_bytes;
    LegacyImage image;
    image.rebase = {done, done, done};
    image.lazy_bind = {done};
    image.exports = {0, 0};
    const auto valid = image.build();
    const auto inspection = inspect_bytes(valid);
    ASSERT_TRUE(inspection) << inspection.error().message;
    ASSERT_TRUE(inspection->dyld_info);
    EXPECT_TRUE(inspection->unknown_required_commands.empty());
    EXPECT_EQ(inspection->dyld_info->rebase.file_offset, linkedit_offset);
    EXPECT_EQ(inspection->dyld_info->rebase.size, 3);
    EXPECT_EQ(inspection->dyld_info->bind.size, 0);
    EXPECT_EQ(inspection->dyld_info->lazy_bind.file_offset, linkedit_offset + 3 * table_capacity);
    EXPECT_EQ(inspection->dyld_info->lazy_bind.size, 1);
    ASSERT_TRUE(inspection->exports_trie);
    EXPECT_EQ(inspection->exports_trie->file_offset, linkedit_offset + 4 * table_capacity);
    EXPECT_EQ(inspection->exports_trie->size, 2);

    const auto command = command_offset(valid, 0x80000022);
    const auto expect_malformed = [](const std::vector<std::byte>& bytes, const char* what)
    {
        const auto result = inspect_bytes(bytes);
        ASSERT_FALSE(result) << what;
        EXPECT_EQ(result.error().code, ErrorCode::malformed) << what;
    };
    auto bytes = valid;
    put_le(bytes, command + 8 + 3 * 8, bytes.size());
    expect_malformed(bytes, "lazy bind table starts at the end of the slice");
    bytes = valid;
    put_le(bytes, command, 0x22);
    put_le(bytes, command + 4, 40);
    put_le(bytes, command + 40, 0x1b);
    put_le(bytes, command + 44, 8);
    expect_malformed(bytes, "truncated command");
    image.repeat_dyld_info = true;
    expect_malformed(image.build(), "duplicate command");
    image.repeat_dyld_info = false;
    image.add_chained_command = true;
    bytes = image.build();
    put_le(bytes, command_offset(bytes, 0x80000034), 0x80000033);
    expect_malformed(bytes, "two export tries");

    image.add_chained_command = false;
    image.exports.clear();
    const auto without_exports = inspect_bytes(image.build());
    ASSERT_TRUE(without_exports) << without_exports.error().message;
    EXPECT_FALSE(without_exports->exports_trie);
}

struct Rejection
{
    const char* name;
    ErrorCode code;
    std::string_view reason;
    void (*mutate)(LegacyImage&);
};

TEST(MachODyldInfo, RejectsMalformedAndUnsupportedOpcodeStreams)
{
    constexpr auto malformed = ErrorCode::malformed;
    constexpr auto unsupported = ErrorCode::unsupported_fixups;
    const std::array rejections{
        Rejection{"unknown weak symbol flags", unsupported, "symbol flags",
                  [](LegacyImage& image)
                  {
                      image.weak_bind = symbol(0x02, "_unknown");
                  }},
        Rejection{"chained fixups in the same image", unsupported, "both chained and dyld-info",
                  [](LegacyImage& image)
                  {
                      image.add_chained_command = true;
                  }},
        Rejection{"rebase before segment", malformed, "precedes its segment",
                  [](LegacyImage& image)
                  {
                      image.rebase = {rebase_type | 1, rebase_times | 1};
                  }},
        Rejection{"rebase without a type", unsupported, "only pointer rebases",
                  [](LegacyImage& image)
                  {
                      image.rebase = {rebase_segment | data_segment_index, 0, rebase_times | 1};
                  }},
        Rejection{"text-relative rebase", unsupported, "only pointer rebases",
                  [](LegacyImage& image)
                  {
                      image.rebase = {rebase_type | 2, rebase_segment | data_segment_index, 0,
                                      rebase_times | 1};
                  }},
        Rejection{"rebase in read-only __TEXT", malformed, "outside writable data",
                  [](LegacyImage& image)
                  {
                      image.rebase = {rebase_type | 1, rebase_segment | 1, 0x40, rebase_times | 1};
                  }},
        Rejection{"segment index past the load commands", malformed, "segment index exceeds",
                  [](LegacyImage& image)
                  {
                      image.rebase = {rebase_type | 1, rebase_segment | 4, 0, rebase_times | 1};
                  }},
        Rejection{"rebase straddling the file-backed data", malformed,
                  "leaves the file-backed segment",
                  [](LegacyImage& image)
                  {
                      image.rebase = rebase_prefix + Opcodes{rebase_add, 0xf9, 0x01, // 249
                                                             rebase_times | 1};
                  }},
        Rejection{"count that runs past the segment", malformed, "leaves the file-backed segment",
                  [](LegacyImage& image)
                  {
                      image.rebase =
                          rebase_prefix + Opcodes{rebase_uleb_times, 0xff, 0xff, 0xff, 0xff, 0x0f};
                  }},
        Rejection{"unknown rebase opcode", malformed, "unknown dyld-info rebase opcode",
                  [](LegacyImage& image)
                  {
                      image.rebase = rebase_prefix + Opcodes{0x90};
                  }},
        Rejection{"truncated rebase operand", malformed, "rebase operand",
                  [](LegacyImage& image)
                  {
                      image.rebase = rebase_prefix + Opcodes{rebase_add, 0x80};
                  }},
        Rejection{"operand wider than 64 bits", malformed, "rebase operand",
                  [](LegacyImage& image)
                  {
                      image.rebase =
                          rebase_prefix + Opcodes{rebase_add, 0x80, 0x80, 0x80, 0x80, 0x80,
                                                  0x80,       0x80, 0x80, 0x80, 0x02};
                  }},
        Rejection{"rebase target outside the image", unsupported, "rebase target outside segments",
                  [](LegacyImage& image)
                  {
                      image.data[0] = image_base + 0x4000;
                      image.rebase = rebase_prefix + Opcodes{rebase_times | 1};
                  }},
        Rejection{"rebase target in __PAGEZERO", unsupported, "rebase target outside segments",
                  [](LegacyImage& image)
                  {
                      image.data[0] = 0x1000;
                      image.rebase = rebase_prefix + Opcodes{rebase_times | 1};
                  }},
        Rejection{"duplicate rebase", malformed, "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.rebase = rebase_prefix + Opcodes{rebase_times | 1} + rebase_prefix +
                                     Opcodes{rebase_times | 1};
                  }},
        Rejection{"rebase table outside __LINKEDIT", malformed,
                  "rebase table lies outside __LINKEDIT",
                  [](LegacyImage& image)
                  {
                      image.rebase = {done, done};
                      image.linkedit_file_size = 1;
                  }},
        Rejection{"bind without a symbol", malformed, "precedes its symbol or library ordinal",
                  [](LegacyImage& image)
                  {
                      image.bind = {bind_type | 1, bind_segment | data_segment_index, 0,
                                    bind_ordinal | 1, bind_do};
                  }},
        Rejection{"bind without an ordinal", malformed, "precedes its symbol or library ordinal",
                  [](LegacyImage& image)
                  {
                      image.bind = Opcodes{bind_type | 1, bind_segment | data_segment_index, 0} +
                                   symbol(0, "_first") + Opcodes{bind_do};
                  }},
        Rejection{"bind without a type", unsupported, "only pointer binds",
                  [](LegacyImage& image)
                  {
                      image.bind = Opcodes{bind_segment | data_segment_index, 0, bind_ordinal | 1} +
                                   symbol(0, "_first") + Opcodes{bind_do};
                  }},
        Rejection{"ordinal past the dependency list", malformed,
                  "ordinal is outside dependency list",
                  [](LegacyImage& image)
                  {
                      image.bind = {bind_ordinal | 2};
                  }},
        Rejection{"wide ordinal past the dependency list", malformed,
                  "ordinal is outside dependency list",
                  [](LegacyImage& image)
                  {
                      image.bind = {bind_ordinal_uleb, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f};
                  }},
        Rejection{"unknown special ordinal", malformed, "ordinal is outside dependency list",
                  [](LegacyImage& image)
                  {
                      image.bind = {bind_special | 0xc};
                  }},
        Rejection{"symbol flags other than weak import", unsupported, "symbol flags",
                  [](LegacyImage& image)
                  {
                      image.bind = symbol(8, "_first");
                  }},
        Rejection{"empty symbol", malformed, "symbol is empty",
                  [](LegacyImage& image)
                  {
                      image.bind = {bind_symbol, 0};
                  }},
        Rejection{"unterminated symbol", malformed, "symbol is empty",
                  [](LegacyImage& image)
                  {
                      image.bind = {bind_symbol, 'x'};
                  }},
        Rejection{"truncated addend", malformed, "addend",
                  [](LegacyImage& image)
                  {
                      image.bind = {bind_addend, 0x80};
                  }},
        Rejection{"threaded bind opcode", unsupported, "unsupported dyld-info bind opcode",
                  [](LegacyImage& image)
                  {
                      image.bind = {0xd0};
                  }},
        Rejection{"overlapping binds", malformed, "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix +
                                   Opcodes{bind_do, bind_segment | data_segment_index, 4, bind_do};
                  }},
        Rejection{"repeated bind of another symbol", malformed, "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix +
                                   Opcodes{bind_do, bind_segment | data_segment_index, 0} +
                                   symbol(0, "_second") + Opcodes{bind_do};
                  }},
        Rejection{"repeated bind from another library", malformed, "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix + Opcodes{bind_do, bind_segment | data_segment_index,
                                                         0, bind_special, bind_do};
                  }},
        Rejection{"repeated bind with another addend", malformed, "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix + Opcodes{bind_do, bind_segment | data_segment_index,
                                                         0,       bind_addend,
                                                         1,       bind_do};
                  }},
        Rejection{"repeated bind as a weak import", malformed, "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix +
                                   Opcodes{bind_do, bind_segment | data_segment_index, 0} +
                                   symbol(1, "_first") + Opcodes{bind_do};
                  }},
        Rejection{"repeated weak bind of another symbol", malformed, "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.weak_bind = weak_prefix +
                                        Opcodes{bind_do, bind_segment | data_segment_index, 0} +
                                        symbol(0, "_second") + Opcodes{bind_do};
                  }},
        Rejection{"weak bind over a bind with another addend", malformed,
                  "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix + Opcodes{bind_do};
                      image.weak_bind = weak_prefix + Opcodes{bind_addend, 1, bind_do};
                  }},
        Rejection{"weak bind partially overlapping its ordinary bind", malformed,
                  "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix + Opcodes{bind_do};
                      image.weak_bind = weak_prefix + Opcodes{bind_add, 4, bind_do};
                  }},
        Rejection{"weak bind over two different ordinary binds", malformed,
                  "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.bind = bind_prefix + Opcodes{bind_do, bind_segment | data_segment_index,
                                                         0, bind_special, bind_do};
                      image.weak_bind = weak_prefix + Opcodes{bind_do};
                  }},
        Rejection{"regular and lazy bind of one lazy pointer", malformed,
                  "duplicate or overlapping",
                  [](LegacyImage& image)
                  {
                      image.data_section = lazy_pointers(0, 1);
                      image.bind = Opcodes{bind_type | 1, bind_segment | data_segment_index, 0,
                                           bind_ordinal | 1} +
                                   symbol(0, "_lazy") + Opcodes{bind_do};
                      image.lazy_bind = lazy_binds({0});
                  }},
        Rejection{"bind partially overlapping a rebase", malformed, "partially overlaps a rebase",
                  [](LegacyImage& image)
                  {
                      image.rebase = rebase_prefix + Opcodes{rebase_times | 1};
                      image.bind = bind_prefix + Opcodes{bind_add, 4, bind_do};
                  }},
        Rejection{"address arithmetic in the lazy table", malformed,
                  "not valid in the lazy bind table",
                  [](LegacyImage& image)
                  {
                      image.lazy_bind = {bind_add, 8};
                  }},
        Rejection{"type opcode in the lazy table", malformed, "not valid in the lazy bind table",
                  [](LegacyImage& image)
                  {
                      image.lazy_bind = {bind_type | 1};
                  }},
    };
    for (const auto& rejection : rejections)
    {
        auto image = rebasing_image();
        image.dependencies = {"@loader_path/a"};
        rejection.mutate(image);
        const auto fixups = inspect_fixups(image.build());
        ASSERT_FALSE(fixups) << rejection.name;
        EXPECT_EQ(fixups.error().code, rejection.code) << rejection.name;
        EXPECT_NE(fixups.error().message.find(rejection.reason), std::string::npos)
            << rejection.name << ": " << fixups.error().message;
    }
}

class MachODyldInfoGraph : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        auto pattern =
            (std::filesystem::temp_directory_path() / "maccompat-dyld-info-XXXXXX").string();
        const auto* directory = mkdtemp(pattern.data());
        ASSERT_NE(directory, nullptr);
        root_ = directory;
    }

    void TearDown() override
    {
        std::error_code status;
        std::filesystem::remove_all(root_, status);
        EXPECT_FALSE(status);
    }

    void write(const char* name, const LegacyImage& image)
    {
        const auto bytes = image.build();
        std::ofstream stream(root_ / name, std::ios::binary);
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        ASSERT_TRUE(stream);
    }

    static LegacyImage provider()
    {
        LegacyImage image;
        // _first at image offset 0x1040 and _second at 0x1048.
        image.exports = {0,   2,   '_', 'f', 'i', 'r', 's',  't',  0, 19, '_', 's',  'e',  'c', 'o',
                         'n', 'd', 0,   24,  3,   0,   0xc0, 0x20, 0, 3,  0,   0xc8, 0x20, 0};
        return image;
    }

    static LegacyImage consumer()
    {
        auto image = rebasing_image();
        image.dependencies = {"@loader_path/provider"};
        image.data[1] = image_base + data_offset + 0x20;
        image.data[13] = 0x1234;
        image.rebase = rebase_prefix + Opcodes{rebase_times | 2, done};
        image.bind = Opcodes{bind_type | 1,
                             bind_segment | data_segment_index,
                             96,
                             bind_ordinal | 1,
                             bind_addend,
                             5} +
                     symbol(0, "_first") + Opcodes{bind_do, bind_addend, 0} + symbol(1, "_absent") +
                     Opcodes{bind_do, done};
        image.lazy_bind = Opcodes{bind_segment | data_segment_index, 0, bind_ordinal | 1} +
                          symbol(0, "_second") + Opcodes{bind_do, done};
        return image;
    }

    static std::uintptr_t slot(const logic_compat::macho::MappedImage& mapping, std::size_t index)
    {
        std::uintptr_t value = 0;
        std::memcpy(&value, mapping.host_base() + data_offset + index * 8, sizeof(value));
        return value;
    }

    std::filesystem::path root_;
};

TEST_F(MachODyldInfoGraph, AppliesRebasesBindsAndLazyBindsAgainstDyldInfoExports)
{
    write("provider", provider());
    write("consumer", consumer());
    const auto exported = logic_compat::macho::lookup_export(provider().build(), "_second");
    ASSERT_TRUE(exported && *exported);
    EXPECT_EQ((*exported)->value, 0x1048);

    const auto bound = logic_compat::macho::bind_graph(root_ / "consumer", root_);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 2);
    const auto& mapping = bound->mappings()[0];
    const auto provider_base = reinterpret_cast<std::uintptr_t>(bound->mappings()[1].host_base());
    EXPECT_EQ(slot(mapping, 0), provider_base + 0x1048);
    EXPECT_EQ(slot(mapping, 1),
              reinterpret_cast<std::uintptr_t>(mapping.host_base()) + data_offset + 0x20);
    EXPECT_EQ(slot(mapping, 2), image_base + 0x10);
    EXPECT_EQ(slot(mapping, 12), provider_base + 0x1040 + 5);
    EXPECT_EQ(slot(mapping, 13), 0);
}

TEST_F(MachODyldInfoGraph, BindsToHostImageSymbolsWhenNoFileProvidesTheInstallName)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::HostImage;
    using logic_compat::macho::HostSymbol;
    static std::array<char, 16> first{};
    static const char second = 0;
    const auto address = [](const auto& object)
    {
        return reinterpret_cast<std::uintptr_t>(&object);
    };
    const std::array symbols{HostSymbol{"_first", address(first), sizeof(first)},
                             HostSymbol{"_second", address(second)}};
    constexpr std::string_view host_name = "/maccompat-test/libhost.dylib";
    const std::array hosts{HostImage{host_name, symbols},
                           HostImage{"/maccompat-test/unused.dylib", {}}};
    auto image = consumer();
    image.dependencies = {std::string(host_name)};
    write("consumer", image);
    const auto bind = [&](std::span<const HostImage> images)
    {
        return logic_compat::macho::bind_graph(root_ / "consumer", root_,
                                               AbsoluteInstallNames::host_paths, images);
    };
    const auto bound = bind(hosts);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->graph().images.size(), 2);
    EXPECT_FALSE(bound->graph().images[0].host_provided);
    EXPECT_TRUE(bound->graph().images[1].host_provided);
    EXPECT_EQ(bound->graph().images[1].path, host_name);
    EXPECT_EQ(bound->mappings()[1].size(), 0);
    EXPECT_FALSE(bound->writable_export(1, "_first", 1));
    ASSERT_TRUE(bound->initializers());
    EXPECT_TRUE(bound->initializers()->empty());
    const auto& mapping = bound->mappings()[0];
    EXPECT_EQ(slot(mapping, 0), address(second));
    EXPECT_EQ(slot(mapping, 12), address(first) + 5);
    EXPECT_EQ(slot(mapping, 13), 0);

    const auto missing = bind({});
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::missing_dependency);

    const std::array without_second{HostImage{host_name, std::span(symbols).first(1)}};
    const auto unresolved = bind(without_second);
    ASSERT_FALSE(unresolved);
    EXPECT_EQ(unresolved.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(unresolved.error().message.find("_second from host image " + std::string(host_name)),
              std::string::npos)
        << unresolved.error().message;

    // _second has no size, so the addend of 5 that _first accepts is refused.
    const std::array swapped{HostSymbol{"_first", address(second)},
                             HostSymbol{"_second", address(first)}};
    const std::array swapped_hosts{HostImage{host_name, swapped}};
    const auto addend = bind(swapped_hosts);
    ASSERT_FALSE(addend);
    EXPECT_EQ(addend.error().code, ErrorCode::unsupported_binding);

    // A resolver supplies names the table lacks; the table still wins, and a
    // resolved symbol has no size, so the addend on _first is refused.
    struct Resolver
    {
        std::uintptr_t second;
        int calls = 0;
    } resolver{address(second)};
    const auto resolve = [](std::string_view name, void* context) -> std::uintptr_t
    {
        auto& state = *static_cast<Resolver*>(context);
        ++state.calls;
        return name == "_second" ? state.second : 0;
    };
    const std::array resolving{
        HostImage{host_name, std::span(symbols).first(1), resolve, &resolver}};
    const auto resolved = bind(resolving);
    ASSERT_TRUE(resolved) << resolved.error().message;
    EXPECT_EQ(slot(resolved->mappings()[0], 0), address(second));
    EXPECT_EQ(slot(resolved->mappings()[0], 12), address(first) + 5);
    EXPECT_EQ(slot(resolved->mappings()[0], 13), 0);
    EXPECT_EQ(resolver.calls, 2);
    const std::array only_resolver{HostImage{host_name,
                                             {},
                                             [](std::string_view, void* context)
                                             {
                                                 return *static_cast<std::uintptr_t*>(context);
                                             },
                                             &resolver.second}};
    const auto unsized = bind(only_resolver);
    ASSERT_FALSE(unsized);
    EXPECT_EQ(unsized.error().code, ErrorCode::unsupported_binding);

    const std::array duplicate{hosts[0], hosts[0]};
    const auto repeated = bind(duplicate);
    ASSERT_FALSE(repeated);
    EXPECT_EQ(repeated.error().code, ErrorCode::unsupported_binding);
}

TEST_F(MachODyldInfoGraph, DeferredHostRejectsLazyImportsAndCannotSupplyAnExport)
{
    using logic_compat::macho::AbsoluteInstallNames;
    using logic_compat::macho::HostImage;
    using logic_compat::macho::HostSymbol;
    constexpr std::string_view name = "/maccompat-test/deferred.dylib";
    auto image = consumer();
    image.dependencies = {std::string(name)};
    image.bind.clear();
    write("consumer", image);

    std::array hosts{HostImage{.install_name = name, .symbols = {}, .deferred = true}};
    const auto bind = [&]
    {
        return logic_compat::macho::bind_graph(root_ / "consumer", root_,
                                               AbsoluteInstallNames::host_paths, hosts);
    };
    const auto lazy_import = bind();
    ASSERT_FALSE(lazy_import);
    EXPECT_EQ(lazy_import.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(lazy_import.error().message.find("cannot defer /maccompat-test/deferred.dylib: "
                                               "imports _second"),
              std::string::npos);

    const std::array symbols{HostSymbol{"_second", 1}};
    hosts[0].symbols = symbols;
    const auto contradictory = bind();
    ASSERT_FALSE(contradictory);
    EXPECT_EQ(contradictory.error().code, ErrorCode::unsupported_binding);
}

// Returns, which a real handler must not: the entry still may not return.
void report_missing(const logic_compat::macho::MissingLazyImport& import) noexcept
{
    std::fprintf(stderr, "missing %s for %s in %s\n", import.symbol.c_str(),
                 import.importer.c_str(), import.provider.c_str());
}

class MachOLazyImports : public MachODyldInfoGraph
{
  protected:
    static constexpr std::string_view host_name = "/maccompat-test/libhost.dylib";
    static inline std::array<char, 16> first{};
    static inline const char second = 0;

    template <typename Object> static std::uintptr_t address(const Object& object)
    {
        return reinterpret_cast<std::uintptr_t>(&object);
    }

    // consumer() with its lazy pointer to _second in a lazy symbol pointer section.
    static LegacyImage lazy_consumer()
    {
        auto image = consumer();
        image.dependencies = {std::string(host_name)};
        image.data_section = lazy_pointers(0, 1);
        return image;
    }

    auto bind(const LegacyImage& image, bool provide_second,
              logic_compat::macho::MissingLazyHandler handler = &report_missing)
    {
        using logic_compat::macho::HostImage;
        using logic_compat::macho::HostSymbol;
        write("consumer", image);
        const std::array symbols{HostSymbol{"_first", address(first), sizeof(first)},
                                 HostSymbol{"_second", address(second)}};
        const std::array hosts{
            HostImage{host_name, std::span(symbols).first(provide_second ? 2 : 1)}};
        return logic_compat::macho::bind_graph(
            root_ / "consumer", root_, logic_compat::macho::AbsoluteInstallNames::host_paths, hosts,
            handler);
    }
};

TEST_F(MachOLazyImports, DefersAMissingLazyPointerImportUntilItIsCalled)
{
    const auto bound = bind(lazy_consumer(), false);
    ASSERT_TRUE(bound) << bound.error().message;
    const auto missing = bound->missing_lazy_imports();
    ASSERT_EQ(missing.size(), 1);
    EXPECT_EQ(missing[0].symbol, "_second");
    EXPECT_EQ(missing[0].importer, bound->graph().images[0].path.string());
    EXPECT_EQ(missing[0].provider, host_name);
    const auto& mapping = bound->mappings()[0];
    EXPECT_EQ(slot(mapping, 12), address(first) + 5);
    EXPECT_EQ(slot(mapping, 13), 0);
    const auto entry = slot(mapping, 0);
    ASSERT_NE(entry, 0);
    EXPECT_EXIT(reinterpret_cast<void (*)()>(entry)(), ::testing::KilledBySignal(SIGABRT),
                "^missing _second for .*/consumer in /maccompat-test/libhost.dylib\n$");

    const auto strict = bind(lazy_consumer(), false, nullptr);
    ASSERT_FALSE(strict);
    EXPECT_EQ(strict.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(strict.error().message.find(
                  "missing strong import _second from host image /maccompat-test/libhost.dylib"),
              std::string::npos)
        << strict.error().message;
}

TEST_F(MachOLazyImports, ProvidedAndWeakLazyImportsGetNoEntry)
{
    const auto provided = bind(lazy_consumer(), true);
    ASSERT_TRUE(provided) << provided.error().message;
    EXPECT_TRUE(provided->missing_lazy_imports().empty());
    EXPECT_EQ(slot(provided->mappings()[0], 0), address(second));

    auto image = lazy_consumer();
    image.lazy_bind = Opcodes{bind_segment | data_segment_index, 0, bind_ordinal | 1} +
                      symbol(1, "_second") + Opcodes{bind_do, done};
    const auto weak = bind(image, false);
    ASSERT_TRUE(weak) << weak.error().message;
    EXPECT_TRUE(weak->missing_lazy_imports().empty());
    EXPECT_EQ(slot(weak->mappings()[0], 0), 0);
}

TEST_F(MachOLazyImports, EveryOtherMissingStrongImportStillFailsTheBind)
{
    struct Case
    {
        const char* name;
        void (*mutate)(LegacyImage&);
    };
    const std::array cases{
        Case{"lazy stream outside a lazy pointer section",
             [](LegacyImage& image)
             {
                 image.data_section.reset();
             }},
        Case{"lazy stream into a non-lazy pointer section",
             [](LegacyImage& image)
             {
                 image.data_section->flags = non_lazy_symbol_pointers;
             }},
        Case{"lazy pointer section ending inside the slot",
             [](LegacyImage& image)
             {
                 image.data_section->size = 7;
             }},
        Case{"import also bound through a non-lazy slot",
             [](LegacyImage& image)
             {
                 image.bind = Opcodes{bind_type | 1, bind_segment | data_segment_index, 24,
                                      bind_ordinal | 1} +
                              symbol(0, "_second") + Opcodes{bind_do, done};
             }},
        Case{"lazy import with an addend",
             [](LegacyImage& image)
             {
                 image.lazy_bind = Opcodes{bind_segment | data_segment_index, 0, bind_ordinal | 1,
                                           bind_addend, 1} +
                                   symbol(0, "_second") + Opcodes{bind_do, done};
             }},
        Case{"import in the regular bind table",
             [](LegacyImage& image)
             {
                 image.lazy_bind.clear();
                 image.bind = Opcodes{bind_type | 1, bind_segment | data_segment_index, 0,
                                      bind_ordinal | 1} +
                              symbol(0, "_second") + Opcodes{bind_do, done};
             }},
        // dyld would defer this one too; the weak bind leaves the lazy import without a slot.
        Case{"lazy pointer replaced by a weak bind",
             [](LegacyImage& image)
             {
                 image.weak_bind =
                     symbol(0, "_second") +
                     Opcodes{bind_type | 1, bind_segment | data_segment_index, 0, bind_do, done};
             }},
    };
    for (const auto& entry : cases)
    {
        auto image = lazy_consumer();
        entry.mutate(image);
        const auto bound = bind(image, false);
        ASSERT_FALSE(bound) << entry.name;
        EXPECT_EQ(bound.error().code, ErrorCode::unresolved_symbol) << entry.name;
        EXPECT_NE(bound.error().message.find("missing strong import _second from host image " +
                                             std::string(host_name)),
                  std::string::npos)
            << entry.name << ": " << bound.error().message;
    }
}

TEST_F(MachOLazyImports, AMissingClassReferenceIsNeverDeferredWhateverItsSectionType)
{
    using logic_compat::macho::HostImage;
    using logic_compat::macho::HostSymbol;
    auto image = lazy_consumer();
    image.bind.clear();
    image.lazy_bind = Opcodes{bind_segment | data_segment_index, 0, bind_ordinal | 1} +
                      symbol(0, "_OBJC_CLASS_$_Gone") + Opcodes{bind_do, done};
    const std::array symbols{HostSymbol{"_OBJC_CLASS_$_Gone", address(first)}};
    const auto bind_with = [&](bool provided)
    {
        write("consumer", image);
        const std::array hosts{HostImage{host_name, std::span(symbols).first(provided ? 1 : 0)}};
        return logic_compat::macho::bind_graph(
            root_ / "consumer", root_, logic_compat::macho::AbsoluteInstallNames::host_paths, hosts,
            &report_missing);
    };
    const auto expect_strict = [&](const char* what)
    {
        const auto provided = bind_with(true);
        ASSERT_TRUE(provided) << what << ": " << provided.error().message;
        EXPECT_EQ(provided->class_imports().size(), 1) << what;
        EXPECT_TRUE(provided->missing_lazy_imports().empty()) << what;
        const auto missing = bind_with(false);
        ASSERT_FALSE(missing) << what;
        EXPECT_EQ(missing.error().code, ErrorCode::unresolved_symbol) << what;
        EXPECT_NE(missing.error().message.find("missing strong import _OBJC_CLASS_$_Gone"),
                  std::string::npos)
            << what << ": " << missing.error().message;
    };

    // In a real lazy pointer section the slot is not a class reference and may be deferred.
    auto deferred = bind_with(false);
    ASSERT_TRUE(deferred) << deferred.error().message;
    EXPECT_TRUE(deferred->class_imports().empty());
    EXPECT_EQ(deferred->missing_lazy_imports().size(), 1);

    image.data_section->name = "__objc_classrefs";
    expect_strict("class references typed as lazy pointers");
    image.data_section->flags = regular_section;
    expect_strict("class references");
    image.more_data_sections = {lazy_pointers(0, 1)};
    expect_strict("class references under a lazy pointer section");
    std::swap(*image.data_section, image.more_data_sections.front());
    expect_strict("a lazy pointer section over class references");
}

TEST_F(MachOLazyImports, ADeferredHostImageStillRejectsALazyPointerImport)
{
    using logic_compat::macho::HostImage;
    write("consumer", lazy_consumer());
    const std::array hosts{HostImage{.install_name = host_name, .symbols = {}, .deferred = true}};
    const auto bound = logic_compat::macho::bind_graph(
        root_ / "consumer", root_, logic_compat::macho::AbsoluteInstallNames::host_paths, hosts,
        &report_missing);
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::unresolved_symbol);
    EXPECT_NE(bound.error().message.find("cannot defer"), std::string::npos)
        << bound.error().message;
}

TEST(MachOTextStub, ListsSymbolsAndFoldsClassPairsIntoObjcClasses)
{
    using logic_compat::macho::HostSymbol;
    const std::array symbols{
        HostSymbol{"_objc_msgSend", 1}, HostSymbol{"_OBJC_CLASS_$_NSObject", 2},
        HostSymbol{"_OBJC_METACLASS_$_NSObject", 3}, HostSymbol{"_OBJC_CLASS_$_Lonely", 4},
        HostSymbol{"dyld_stub_binder", 5}};
    EXPECT_EQ(logic_compat::macho::text_stub({"/usr/lib/libexample.dylib", symbols}),
              "--- !tapi-tbd\n"
              "tbd-version: 4\n"
              "targets: [ x86_64-macos ]\n"
              "install-name: '/usr/lib/libexample.dylib'\n"
              "exports:\n"
              "  - targets: [ x86_64-macos ]\n"
              "    symbols: [ '_objc_msgSend', '_OBJC_CLASS_$_Lonely', 'dyld_stub_binder' ]\n"
              "    objc-classes: [ 'NSObject' ]\n"
              "...\n");
    EXPECT_EQ(logic_compat::macho::text_stub({"/empty", {}}),
              "--- !tapi-tbd\ntbd-version: 4\ntargets: [ x86_64-macos ]\n"
              "install-name: '/empty'\nexports:\n  - targets: [ x86_64-macos ]\n...\n");
}

TEST_F(MachODyldInfoGraph, AFileUnderTheRootTakesPrecedenceOverAHostImage)
{
    using logic_compat::macho::HostImage;
    using logic_compat::macho::HostSymbol;
    static const char unused = 0;
    const std::array symbols{HostSymbol{"_first", reinterpret_cast<std::uintptr_t>(&unused), 16},
                             HostSymbol{"_second", reinterpret_cast<std::uintptr_t>(&unused)}};
    const std::array hosts{HostImage{"@loader_path/provider", symbols}};
    write("provider", provider());
    write("consumer", consumer());
    const auto bound = logic_compat::macho::bind_graph(
        root_ / "consumer", root_, logic_compat::macho::AbsoluteInstallNames::host_paths, hosts);
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->graph().images.size(), 2);
    EXPECT_FALSE(bound->graph().images[1].host_provided);
    EXPECT_EQ(slot(bound->mappings()[0], 0),
              reinterpret_cast<std::uintptr_t>(bound->mappings()[1].host_base()) + 0x1048);
}

TEST_F(MachODyldInfoGraph, ReportsAMissingStrongImportFromEitherBindTable)
{
    write("provider", provider());
    for (const bool lazy : {false, true})
    {
        auto image = consumer();
        auto& table = lazy ? image.lazy_bind : image.bind;
        *std::next(std::ranges::find(table, '_')) = 'x';
        write("consumer", image);
        const auto bound = logic_compat::macho::bind_graph(root_ / "consumer", root_);
        ASSERT_FALSE(bound);
        EXPECT_EQ(bound.error().code, ErrorCode::unresolved_symbol) << bound.error().message;
    }
}

class MachORepeatedBindGraph : public MachODyldInfoGraph
{
  protected:
    static constexpr std::uint32_t weak_defines = 0x8000; // MH_WEAK_DEFINES
    static constexpr std::size_t first_flags = 20;        // in provider().exports
    static constexpr std::uint8_t weak_definition = 4;

    // Slot 12 is bound twice to _first from the last dependency and twice more by weak lookup.
    static LegacyImage consumer(std::vector<std::string> dependencies)
    {
        LegacyImage image;
        const auto ordinal = static_cast<std::uint8_t>(bind_ordinal | dependencies.size());
        image.dependencies = std::move(dependencies);
        image.bind = Opcodes{bind_type | 1, bind_segment | data_segment_index, 96, ordinal} +
                     symbol(0, "_first") + bind_twice + Opcodes{done};
        image.weak_bind = symbol(0, "_first") +
                          Opcodes{bind_type | 1, bind_segment | data_segment_index, 96} +
                          bind_twice + Opcodes{done};
        return image;
    }

    // Defines _first weakly at 0x1048 where provider() has it at 0x1040.
    static LegacyImage early()
    {
        auto image = provider();
        image.flags = weak_defines;
        image.exports[first_flags] = weak_definition;
        image.exports[first_flags + 1] = 0xc8;
        return image;
    }

    auto bind()
    {
        write("consumer", consumer({"@loader_path/early", "@loader_path/provider"}));
        return logic_compat::macho::bind_graph(root_ / "consumer", root_);
    }

    static std::uintptr_t base(const logic_compat::macho::BoundGraph& graph, std::size_t index)
    {
        return reinterpret_cast<std::uintptr_t>(graph.mappings()[index].host_base());
    }
};

TEST_F(MachORepeatedBindGraph, TheWeakBindSelectsTheFirstWeakDefinitionNotTheOrdinaryProvider)
{
    write("early", early());
    auto ordinary = provider();
    ordinary.flags = weak_defines;
    ordinary.exports[first_flags] = weak_definition;
    write("provider", ordinary);
    auto bound = bind();
    ASSERT_TRUE(bound) << bound.error().message;
    ASSERT_EQ(bound->mappings().size(), 3);
    EXPECT_EQ(slot(bound->mappings()[0], 12), base(*bound, 1) + 0x1048);

    // A later definition that is not weak wins.
    ordinary.exports[first_flags] = 0;
    write("provider", ordinary);
    bound = bind();
    ASSERT_TRUE(bound) << bound.error().message;
    EXPECT_EQ(slot(bound->mappings()[0], 12), base(*bound, 2) + 0x1040);

    // An image without MH_WEAK_DEFINES is not searched.
    ordinary.exports[first_flags] = weak_definition;
    write("provider", ordinary);
    auto unmarked = early();
    unmarked.flags = 0;
    write("early", unmarked);
    bound = bind();
    ASSERT_TRUE(bound) << bound.error().message;
    EXPECT_EQ(slot(bound->mappings()[0], 12), base(*bound, 2) + 0x1040);
}

TEST_F(MachORepeatedBindGraph, TheReplacedOrdinaryImportMustStillResolve)
{
    write("early", early());
    auto ordinary = provider();
    ordinary.flags = weak_defines;
    *std::next(std::ranges::find(ordinary.exports, '_')) = 'x';
    write("provider", ordinary);
    const auto bound = bind();
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::unresolved_symbol) << bound.error().message;
    EXPECT_NE(bound.error().message.find("missing strong import _first"), std::string::npos)
        << bound.error().message;
}

// dyld would keep the ordinary bind here; this loader does not retain it.
TEST_F(MachORepeatedBindGraph, AWeakBindWithoutAnyWeakDefiningImageIsRejected)
{
    auto unmarked = early();
    unmarked.flags = 0;
    write("early", unmarked);
    write("provider", provider());
    const auto bound = bind();
    ASSERT_FALSE(bound);
    EXPECT_EQ(bound.error().code, ErrorCode::unresolved_symbol) << bound.error().message;
    EXPECT_NE(bound.error().message.find("missing coalesced definition _first"), std::string::npos)
        << bound.error().message;
}

} // namespace
