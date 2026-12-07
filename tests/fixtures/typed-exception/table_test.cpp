// SPDX-License-Identifier: GPL-3.0-or-later
#include "../../../compat/objc/darwin/exception_table.hpp"

#include <array>
#include <gtest/gtest.h>

namespace
{
using logic_compat::objc::darwin::detail::catchall_table_size;
using logic_compat::objc::darwin::detail::single_type_table;

// One udata4 call site covering [4, 12), handler at 16. The final sdata4
// points at a GOT slot in the original image; the parser does not dereference it.
constexpr std::array<u8, 24> fixed_table{0xff, 0x9b, 21, 3, 13, 4, 0, 0, 0,  8, 0, 0,
                                         0,    16,   0,  0, 0,  1, 1, 0, 32, 0, 0, 0};

TEST(TypedExceptionTable, AcceptsTheBoundedFixedWidthCallSiteButNotAsCatchAll)
{
    const auto bytes = std::as_bytes(std::span(fixed_table));
    const auto layout = single_type_table(bytes, 17);
    EXPECT_EQ(layout.size, bytes.size());
    EXPECT_EQ(layout.slot_displacement, 32);
    EXPECT_EQ(catchall_table_size(bytes, 17), 0U);
    EXPECT_EQ(single_type_table(bytes, 16).size, 0U);
    for (usize length = 0; length < bytes.size(); ++length)
    {
        EXPECT_EQ(single_type_table(bytes.first(length), 17).size, 0U) << length;
    }
}

TEST(TypedExceptionTable, ChecksFixedWidthFieldsAndEveryReachableAction)
{
    struct Change
    {
        usize offset;
        u8 value;
    };
    for (const auto [offset, value] :
         {Change{1, 0x1b}, Change{3, 2}, Change{4, 12}, Change{8, 1}, Change{12, 0x80},
          Change{17, 2}, Change{18, 2}, Change{19, 0x7d}})
    {
        auto bad = fixed_table;
        bad[offset] = value;
        EXPECT_EQ(single_type_table(std::as_bytes(std::span(bad)), 17).size, 0U) << offset;
    }
}

TEST(TypedExceptionTable, OnlyFollowsTheSingleBackwardLinkToATerminalCleanup)
{
    std::array<u8, 17> table{0xff, 0x9b, 14, 1, 4, 0, 5, 8, 3, 0, 0, 1, 0x7d, 12, 0, 0, 0};
    const auto bytes = std::as_bytes(std::span(table));
    EXPECT_EQ(single_type_table(bytes, 9).size, bytes.size());
    for (const auto next : {1, 0x7f, 0x7e, 0x7c, 0xfd})
    {
        table[12] = next;
        EXPECT_EQ(single_type_table(bytes, 9).size, 0U) << next;
    }
    table[12] = 0x7d;
    table[10] = 2;
    EXPECT_EQ(single_type_table(bytes, 9).size, 0U);
}

TEST(TypedExceptionTable, RetainsCleanupOnlyFrameWithoutResolvingUnusedTypeEntry)
{
    constexpr std::array<u8, 13> cleanup{0xff, 0x9b, 10, 1, 4, 0, 5, 8, 0, 0xfe, 0xff, 0xff, 0xff};
    const auto bytes = std::as_bytes(std::span(cleanup));
    const auto layout = single_type_table(bytes, 9);
    EXPECT_EQ(layout.size, bytes.size());
    EXPECT_EQ(layout.slot_displacement, 0);
    EXPECT_EQ(catchall_table_size(bytes, 9), bytes.size());
}
} // namespace
