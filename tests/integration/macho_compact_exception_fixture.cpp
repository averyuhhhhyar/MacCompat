// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/macho/compact_unwind.hpp>
#include <logic_compat/macho/fixups.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <string_view>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat::macho;

// The fixture linker can retain CIEs even though neither frame has an FDE.
void expect_no_dwarf_frames(std::span<const std::byte> bytes)
{
    while (!bytes.empty())
    {
        ASSERT_GE(bytes.size(), 4U);
        const auto size = logic_compat::decode_integer<u32>(bytes.first<4>(), std::endian::little);
        bytes = bytes.subspan(4);
        if (size == 0)
        {
            EXPECT_TRUE(std::ranges::all_of(bytes,
                                            [](auto byte)
                                            {
                                                return byte == std::byte{};
                                            }));
            return;
        }
        ASSERT_GE(size, 4U);
        ASSERT_LE(size, bytes.size());
        ASSERT_EQ(logic_compat::decode_integer<u32>(bytes.first<4>(), std::endian::little), 0U);
        bytes = bytes.subspan(size);
    }
}

TEST(MachOExceptionFixture, FindsCompactOnlyCleanupAndCatchRecordsInBothFixupFormats)
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    ASSERT_NE(directory, nullptr);
    for (const std::string_view name : {"fixup_chains.dylib", "no_fixup_chains.dylib"})
    {
        SCOPED_TRACE(name);
        const auto path = std::filesystem::path(directory) / name;
        std::ifstream stream(path, std::ios::binary);
        ASSERT_TRUE(stream);
        std::vector<std::byte> file(std::filesystem::file_size(path));
        ASSERT_TRUE(stream.read(reinterpret_cast<char*>(file.data()), file.size()));
        const auto image = inspect_bytes(file, {.collect_symbols = true});
        ASSERT_TRUE(image) << image.error().message;
        EXPECT_EQ(image->chained_fixups.has_value(), name == "fixup_chains.dylib");
        const auto fixups = inspect_fixups(file);
        ASSERT_TRUE(fixups) << fixups.error().message;
        const auto text = std::ranges::find(image->segments, "__TEXT", &Segment::name);
        ASSERT_NE(text, image->segments.end());
        const auto bytes = [&](const Section& section)
        {
            return std::span(file).subspan(image->slice_offset + section.file_offset, section.size);
        };
        const auto frame = std::ranges::find(text->sections, "__eh_frame", &Section::name);
        if (frame != text->sections.end())
        {
            expect_no_dwarf_frames(bytes(*frame));
        }
        const auto compact = std::ranges::find(text->sections, "__unwind_info", &Section::name);
        const auto except = std::ranges::find(text->sections, "__gcc_except_tab", &Section::name);
        ASSERT_NE(compact, text->sections.end());
        ASSERT_NE(except, text->sections.end());
        std::optional<u32> prior_lsda;
        for (const auto* symbol_name : {"_guest_cleanup", "_guest_catch"})
        {
            SCOPED_TRACE(symbol_name);
            const auto symbol = std::ranges::find(image->symbols, symbol_name, &Symbol::name);
            ASSERT_NE(symbol, image->symbols.end());
            const auto start = symbol->value - text->virtual_address;
            const auto record = find_compact_unwind_record(bytes(*compact), start + 1);
            ASSERT_TRUE(record) << record.error().message;
            ASSERT_TRUE(*record);
            EXPECT_EQ((*record)->start_offset, start);
            EXPECT_EQ((*record)->encoding & 0x0f000000U, 0x01000000U); // x86_64 RBP frame
            ASSERT_TRUE((*record)->lsda_offset);
            const auto lsda = *(*record)->lsda_offset;
            ASSERT_GE(lsda, except->address - text->virtual_address);
            EXPECT_LT(lsda - (except->address - text->virtual_address), except->size);
            EXPECT_NE(prior_lsda, lsda);
            prior_lsda = lsda;
            ASSERT_TRUE((*record)->personality_slot_offset);
            const auto bind = std::ranges::find(fixups->binds, *(*record)->personality_slot_offset,
                                                &ChainedBind::location);
            ASSERT_NE(bind, fixups->binds.end());
            ASSERT_LT(bind->import_index, fixups->imports.size());
            EXPECT_EQ(fixups->imports[bind->import_index].symbol, "___objc_personality_v0");
        }
    }
}
} // namespace
