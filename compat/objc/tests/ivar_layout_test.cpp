// SPDX-License-Identifier: GPL-3.0-or-later
#include "../darwin/ivar_ownership.hpp"

#include <array>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat::objc::darwin::detail;
constexpr std::array destructor{MethodRecord{".cxx_destruct", "v16@0:8", nullptr}};
constexpr std::uint32_t arc = 1U << 7;

TEST(IvarLayout, UsesAlignedClassStartAndContinuedSkipAndScanCounts)
{
    std::array<std::int32_t, 16> offsets{};
    std::array<IvarRecord, 16> fields{};
    for (unsigned i = 0; i < fields.size(); ++i)
    {
        offsets[i] = 16 + 16 * 8 + i * 8;
        fields[i] = {&offsets[i], 8, 8, "field", "@"};
    }
    const std::uint8_t layout[] = {0xf0, 0x1f, 0x01, 0};
    const auto result = stage_ivar_ownership(arc, 9, 272, layout, {}, destructor, fields);
    ASSERT_TRUE(result) << result.error();
    for (const auto& field : fields)
    {
        EXPECT_EQ(field.ownership, logic_ivar_strong);
    }
}

TEST(IvarLayout, DoesNotInferOwnershipFromAnObjectTypeInManualCode)
{
    std::int32_t offset = 8;
    std::array fields{IvarRecord{&offset, 8, 8, "item", "@\"OutletItem\""}};
    const std::uint8_t gc_layout[] = {1, 0};
    EXPECT_TRUE(stage_ivar_ownership(0, 8, 16, gc_layout, {}, {}, fields));
    EXPECT_EQ(fields.front().ownership, logic_ivar_unqualified);
}

TEST(IvarLayout, RequiresOneNonoverlappingWholeObjectFieldAndAnOriginalDestructor)
{
    std::int32_t offset = 8;
    const std::uint8_t layout[] = {1, 0};
    std::array fields{IvarRecord{&offset, 8, 8, "x", "@"}};
    EXPECT_FALSE(stage_ivar_ownership(arc, 8, 16, layout, {}, {}, fields));
    EXPECT_FALSE(stage_ivar_ownership(arc, 8, 16, layout, layout, destructor, fields));
    EXPECT_FALSE(stage_ivar_ownership(arc, 8, 15, layout, {}, destructor, fields));
    fields.front().ownership = logic_ivar_unqualified;
    fields.front().alignment = 1;
    EXPECT_FALSE(stage_ivar_ownership(arc, 8, 16, layout, {}, destructor, fields));
    fields.front().alignment = 8;
    fields.front().type = "Q";
    EXPECT_FALSE(stage_ivar_ownership(arc, 8, 16, layout, {}, destructor, fields));
    fields.front().type = "@";
    std::array overlapping{fields.front(), fields.front()};
    EXPECT_FALSE(stage_ivar_ownership(arc, 8, 16, layout, {}, destructor, overlapping));
    offset = 16;
    EXPECT_FALSE(stage_ivar_ownership(arc, 8, 24, layout, {}, destructor, fields));
}

TEST(IvarLayout, InterpretsStrongAndWeakRunsIndependentlyWithinTheDeclaringClass)
{
    std::array<std::int32_t, 4> offsets{24, 32, 40, 48};
    std::array fields{
        IvarRecord{&offsets[0], 8, 8, "weak", "@"},
        IvarRecord{&offsets[1], 8, 8, "unsafe", "@"},
        IvarRecord{&offsets[2], 8, 8, "strong", "@\"Item\""},
        IvarRecord{&offsets[3], 8, 8, "tag", "Q"},
    };
    const std::uint8_t strong[] = {0x21, 0};
    const std::uint8_t weak[] = {0x01, 0};
    EXPECT_FALSE(stage_ivar_ownership(1U << 9, 24, 56, {}, weak, destructor, fields));
    ASSERT_TRUE(stage_ivar_ownership(arc, 24, 56, strong, weak, destructor, fields));
    EXPECT_EQ(fields[0].ownership, logic_ivar_weak);
    EXPECT_EQ(fields[1].ownership, logic_ivar_unsafe);
    EXPECT_EQ(fields[2].ownership, logic_ivar_strong);
    EXPECT_EQ(fields[3].ownership, logic_ivar_unqualified);
}
} // namespace
