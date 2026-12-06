// SPDX-License-Identifier: GPL-3.0-or-later
#include "../darwin/exception_table.hpp"

#include <array>
#include <gtest/gtest.h>

namespace
{
using logic_compat::objc::darwin::detail::catchall_table_size;

// One call spanning [0, 5), landing pad at 8, action 1, null catch type.
constexpr std::array<u8, 15> catchall{0xff, 0x9b, 12, 1, 4, 0, 5, 8, 1, 1, 0, 0, 0, 0, 0};

TEST(ObjcExceptionTable, BoundsTheCopyToCallSitesActionsAndTypeEntry)
{
    const auto data = std::as_bytes(std::span(catchall));
    EXPECT_EQ(catchall_table_size(data, 9), data.size());
    for (usize length = 0; length < data.size(); ++length)
    {
        EXPECT_EQ(catchall_table_size(data.first(length), 9), 0U) << length;
    }
    constexpr std::array<u8, 10> cleanup{0xff, 0xff, 1, 4, 0, 5, 8, 0, 0xca, 0xfe};
    EXPECT_EQ(catchall_table_size(std::as_bytes(std::span(cleanup)), 9), 8U);
}

TEST(ObjcExceptionTable, RejectsUnsupportedEncodingsAndUnsafeReferences)
{
    struct Change
    {
        usize offset;
        u8 value;
    };
    for (auto [offset, value] :
         {Change{0, 1}, Change{1, 0}, Change{2, 11}, Change{3, 3}, Change{4, 8}, Change{5, 0xff},
          Change{6, 10}, Change{7, 9}, Change{8, 2}, Change{9, 2}, Change{10, 1}, Change{11, 1}})
    {
        auto bytes = catchall;
        bytes[offset] = value;
        EXPECT_EQ(catchall_table_size(std::as_bytes(std::span(bytes)), 9), 0U) << offset;
    }
    constexpr std::array<u8, 7> overflow{0xff, 0x9b, 0xff, 0xff, 0xff, 0xff, 0x10};
    EXPECT_EQ(catchall_table_size(std::as_bytes(std::span(overflow)), 9), 0U);
}
} // namespace
