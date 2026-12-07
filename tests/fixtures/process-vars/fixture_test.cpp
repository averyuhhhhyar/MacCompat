// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat;

TEST(ProcessVars, EachLaunchGetsFreshGuestStorage)
{
    const char* const path = std::getenv("MACCOMPAT_PROCESS_VARS_GUEST");
    ASSERT_NE(path, nullptr);
    const std::filesystem::path entry(path);
    const auto bound =
        macho::bind_graph(entry, entry.parent_path(),
                          macho::AbsoluteInstallNames::under_provider_root, runtime::host_images());
    ASSERT_TRUE(bound) << bound.error().message;
    const auto second =
        macho::bind_graph(entry, entry.parent_path(),
                          macho::AbsoluteInstallNames::under_provider_root, runtime::host_images());
    ASSERT_TRUE(second) << second.error().message;

    const auto env = bound->find_export("_environ");
    const auto name = bound->find_export("___progname");
    const auto get_count = bound->find_export("__NSGetArgc");
    const auto get_vector = bound->find_export("__NSGetArgv");
    const auto get_header = bound->find_export("__NSGetMachExecuteHeader");
    ASSERT_TRUE(env && *env);
    ASSERT_TRUE(name && *name);
    ASSERT_TRUE(get_count && *get_count);
    ASSERT_TRUE(get_vector && *get_vector);
    ASSERT_TRUE(get_header && *get_header);
    auto* count = reinterpret_cast<int* (*)()>(*get_count)();
    auto* vector = reinterpret_cast<char*** (*)()>(*get_vector)();
    const auto header = reinterpret_cast<const std::byte* (*)()>(*get_header);
    ASSERT_NE(count, nullptr);
    ASSERT_NE(vector, nullptr);

    char alias[] = "different/argv-zero";
    char payload[] = "payload";
    std::string expected_path = entry.string();
    std::array<char*, 3> argv{alias, payload, expected_path.data()};
    for (const auto* graph : {&*bound, &*second, &*bound})
    {
        const auto result = runtime::run_main(*graph, 3, argv.data());
        ASSERT_TRUE(result) << result.error().message;
        ASSERT_EQ(*result, 0);
        EXPECT_STREQ(payload, "payload");
        EXPECT_EQ(*count, 0);
        EXPECT_EQ(*vector, nullptr);
        EXPECT_EQ(header(), nullptr);
        EXPECT_EQ(*reinterpret_cast<char***>(*env), nullptr);
        EXPECT_EQ(*reinterpret_cast<char**>(*name), nullptr);
    }

    EXPECT_FALSE(runtime::run_main(*bound, -1, argv.data()));
    EXPECT_FALSE(runtime::run_main(*bound, 0, argv.data()));
    EXPECT_FALSE(runtime::run_main(*bound, 1, nullptr));
    argv[1] = nullptr;
    EXPECT_FALSE(runtime::run_main(*bound, 2, argv.data()));
}
} // namespace
