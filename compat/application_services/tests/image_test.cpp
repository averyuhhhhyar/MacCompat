// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/application_services/image.hpp>

#include <algorithm>

#include <gtest/gtest.h>

namespace
{

TEST(ApplicationServicesImage, ProvidesBothProcessManagerFunctions)
{
    using logic_compat::macho::HostSymbol;
    const auto image = logic_compat::application_services::image();
    EXPECT_EQ(
        image.install_name,
        "/System/Library/Frameworks/ApplicationServices.framework/Versions/A/ApplicationServices");
    for (const auto* name : {"_GetProcessForPID", "_CopyProcessName"})
    {
        const auto symbol = std::ranges::find(image.symbols, name, &HostSymbol::name);
        ASSERT_NE(symbol, image.symbols.end()) << name;
        EXPECT_NE(symbol->address, 0U);
        EXPECT_EQ(symbol->size, 0U);
    }
}

} // namespace
