// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/compact_unwind.hpp>

#include <gtest/gtest.h>

namespace logic_compat::macho
{
namespace
{
// Regular page at 68, compressed page at 92, final range ends at 0x180.
std::vector<std::byte> section()
{
    std::vector<std::byte> bytes;
    for (const u32 word :
         {1U,  28U,    1U,          32U, 0U,       32U,      3U,  0x01000000U, 0x100U,     68U,
          68U, 0x140U, 92U,         68U, 0x180U,   0U,       68U, 2U,          0x20008U,   0x100U,
          0U,  0x120U, 0x04000011U, 3U,  0x2000cU, 0x10014U, 0U,  0x01000020U, 0x02030000U})
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<std::byte>((word >> shift) & 0xff));
        }
    }
    return bytes;
}

TEST(CompactUnwind, SelectsHalfOpenRegularAndCompressedRecords)
{
    const auto bytes = section();
    const CompactUnwindRecord expected[]{{0x100, 0x120, 0},
                                         {0x120, 0x140, 0x04000011},
                                         {0x140, 0x160, 0x01000000},
                                         {0x160, 0x180, 0x02030000}};
    for (const auto record : expected)
    {
        for (const auto pc : {record.start_offset, record.end_offset - 1})
        {
            const auto result = find_compact_unwind_record(bytes, pc);
            ASSERT_TRUE(result) << result.error().message;
            ASSERT_TRUE(*result);
            EXPECT_EQ((*result)->start_offset, record.start_offset);
            EXPECT_EQ((*result)->end_offset, record.end_offset);
            EXPECT_EQ((*result)->encoding, record.encoding);
        }
    }
    for (u64 pc : {0xffULL, 0x180ULL, 0x100000140ULL})
    {
        const auto result = find_compact_unwind_record(bytes, pc);
        ASSERT_TRUE(result);
        EXPECT_FALSE(*result);
    }
}

TEST(CompactUnwind, RejectsTruncationAndInvalidSelectedRecords)
{
    const auto bytes = section();
    for (usize length = 1; length < bytes.size(); ++length)
    {
        EXPECT_FALSE(find_compact_unwind_record(std::span(bytes).first(length), 0x140)) << length;
    }
    struct Mutation
    {
        usize offset;
        unsigned value;
        u32 pc;
    };
    for (auto [offset, value, pc] :
         {Mutation{27, 255, 0x100}, Mutation{48, 68, 0x100}, Mutation{60, 1, 0x140},
          Mutation{74, 3, 0x100}, Mutation{84, 0, 0x100}, Mutation{100, 12, 0x140},
          Mutation{108, 64, 0x140}, Mutation{111, 2, 0x140}})
    {
        auto changed = bytes;
        changed[offset] = static_cast<std::byte>(value);
        const auto result = find_compact_unwind_record(changed, pc);
        ASSERT_FALSE(result) << offset;
        EXPECT_EQ(result.error().code, ErrorCode::malformed);
    }
    for (auto offset : {0, 92})
    {
        auto changed = bytes;
        changed[offset] = std::byte{7};
        const auto result = find_compact_unwind_record(changed, 0x140);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, ErrorCode::unsupported_unwind);
    }
}

TEST(CompactUnwind, ResolvesOnlyTheSelectedFunctionsExceptionMetadata)
{
    auto bytes = section();
    bytes.resize(136);
    bytes[12] = std::byte{116}; // personality array after the compressed page
    bytes[16] = std::byte{1};
    bytes[116] = std::byte{0xc0};
    bytes[40] = bytes[52] = std::byte{120};
    bytes[64] = std::byte{128};
    bytes[120] = std::byte{0x60};
    bytes[121] = std::byte{1};
    bytes[124] = std::byte{0xa0};
    bytes[115] = std::byte{0x51};
    const auto result = find_compact_unwind_record(bytes, 0x17f);
    ASSERT_TRUE(result) << result.error().message;
    ASSERT_TRUE(*result);
    EXPECT_EQ((*result)->personality_slot_offset, 0xc0U);
    EXPECT_EQ((*result)->lsda_offset, 0xa0U);
    const auto adjacent = find_compact_unwind_record(bytes, 0x15f);
    ASSERT_TRUE(adjacent && *adjacent);
    EXPECT_FALSE((*adjacent)->personality_slot_offset);
    EXPECT_FALSE((*adjacent)->lsda_offset);
    bytes[115] = std::byte{0x61};
    EXPECT_FALSE(find_compact_unwind_record(bytes, 0x17f));
    bytes[115] = std::byte{0x51};
    bytes[120] = std::byte{0x61};
    EXPECT_FALSE(find_compact_unwind_record(bytes, 0x17f));
    bytes[120] = bytes[128] = std::byte{0x60};
    bytes[129] = std::byte{1};
    bytes[64] = std::byte{136};
    EXPECT_FALSE(find_compact_unwind_record(bytes, 0x17f));
}
} // namespace
} // namespace logic_compat::macho
