// SPDX-License-Identifier: GPL-3.0-or-later
#include "../host_images_internal.hpp"

#include <algorithm>
#include <cwchar>

#include <gtest/gtest.h>
#include <unistd.h>

namespace
{
using namespace logic_compat;

TEST(LibSystemForwards, PublishesHostFunctionAddresses)
{
    std::vector<macho::HostSymbol> exports;
    runtime::append_libsystem_forwards(exports);
    for (const auto& expected : {macho::host_function("_getpid", &::getpid),
                                 macho::host_function("_wcslen", &std::wcslen)})
    {
        const auto found = std::ranges::find(exports, expected.name, &macho::HostSymbol::name);
        ASSERT_NE(found, exports.end()) << expected.name;
        EXPECT_EQ(found->address, expected.address);
        EXPECT_EQ(found->size, 0U);
    }
}

TEST(LibSystemForwards, KeepsExplicitAdapterForApprovedName)
{
    const auto adapter = macho::host_function(
        "_getpid",
        +[]() -> i32
        {
            return 71;
        });
    std::vector exports{adapter};
    runtime::append_libsystem_forwards(exports);
    ASSERT_EQ(std::ranges::count(exports, adapter.name, &macho::HostSymbol::name), 1);
    const auto found = std::ranges::find(exports, adapter.name, &macho::HostSymbol::name);
    EXPECT_EQ(found->address, adapter.address);
}
} // namespace
