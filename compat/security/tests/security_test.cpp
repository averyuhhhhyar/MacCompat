// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/security/image.hpp>

#include <algorithm>

#include <gtest/gtest.h>

namespace
{

TEST(SecurityImage, RejectsAuthorizationWithoutLeavingAnOutputReference)
{
    using logic_compat::macho::HostSymbol;
    const auto image = logic_compat::security::image();
    const auto symbol = std::ranges::find(image.symbols, "_AuthorizationCreate", &HostSymbol::name);
    ASSERT_NE(symbol, image.symbols.end());
    ASSERT_NE(symbol->address, 0U);
    using Create = i32 (*)(const void*, const void*, u32, const void**) noexcept;
    const auto create = reinterpret_cast<Create>(symbol->address);
    const void* authorization = &image;
    EXPECT_EQ(create(nullptr, nullptr, 0, &authorization), -60008);
    EXPECT_EQ(authorization, nullptr);
}

} // namespace
