// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/decode_integer.hpp>
#include <logic_compat/types.hpp>

#include <array>
#include <limits>

#include <gtest/gtest.h>

namespace
{

TEST(DecodeInteger, HandlesUnalignedFieldsInEitherByteOrder)
{
    alignas(u64) constexpr std::array<u8, 9> buffer{0, 1, 2, 3, 4, 5, 6, 7, 8};
    const auto field = std::as_bytes(std::span{buffer}).subspan<1>();
    EXPECT_EQ(logic_compat::decode_integer<u64>(field, std::endian::little), 0x0807060504030201ULL);
    EXPECT_EQ(logic_compat::decode_integer<u64>(field, std::endian::big), 0x0102030405060708ULL);
}

TEST(DecodeInteger, PreservesSignedFieldBits)
{
    constexpr std::array<u8, 2> buffer{0, 0x80};
    const auto field = std::as_bytes(std::span{buffer});
    EXPECT_EQ(logic_compat::decode_integer<i16>(field, std::endian::little),
              std::numeric_limits<i16>::min());
    EXPECT_EQ(logic_compat::decode_integer<i8>(field.last<1>(), std::endian::big), -128);
}

} // namespace
