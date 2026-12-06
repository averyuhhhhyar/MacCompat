// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/os_log/exports.hpp>

#include <algorithm>

#include <gtest/gtest.h>

namespace
{

TEST(OSLogExports, RejectsMissingNamesAndReusesHandlesForTheSameName)
{
    using logic_compat::macho::HostSymbol;
    const auto symbols = logic_compat::os_log::exports();
    const auto symbol = std::ranges::find(symbols, "_os_log_create", &HostSymbol::name);
    ASSERT_NE(symbol, symbols.end());
    ASSERT_NE(symbol->address, 0U);
    using Create = id (*)(const char*, const char*) noexcept;
    const auto create = reinterpret_cast<Create>(symbol->address);
    EXPECT_EQ(create(nullptr, "test"), nullptr);
    EXPECT_EQ(create("test", nullptr), nullptr);
    const auto first = create("org.maccompat.tests", "os_log");
    const auto second = create("org.maccompat.tests", "os_log");
    EXPECT_NE(first, nullptr);
    EXPECT_EQ(first, second);
    objc_release(second);
    objc_release(first);
}

} // namespace
