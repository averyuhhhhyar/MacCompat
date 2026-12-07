// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat;

extern "C" int run_worker(int (*guest)())
{
    int result = -1;
    std::thread worker(
        [&]
        {
            result = guest();
        });
    worker.join();
    return result;
}

class SwiftTSD : public ::testing::TestWithParam<const char*>
{
};

TEST_P(SwiftTSD, BindsFreshKeyAndDestructorOnEachLaunch)
{
    const auto* root = std::getenv("MACCOMPAT_SWIFT_TSD_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto hooks = std::array{macho::host_function("_run_worker", run_worker)};
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    hosts.push_back({"/usr/lib/libSwiftTSDTest.dylib", hooks});
    const auto path = std::filesystem::path(root) / GetParam();

    for (char mode : {'d', 'n', 'z', 'v', 'd'})
    {
        SCOPED_TRACE(mode);
        const auto graph =
            macho::bind_graph(path, root, macho::AbsoluteInstallNames::under_provider_root, hosts);
        ASSERT_TRUE(graph) << graph.error().message;
        char name[] = "swift-tsd";
        char scenario[] = {mode, '\0'};
        char* args[] = {name, scenario, nullptr};
        const auto result = runtime::run_main(*graph, 2, args);
        ASSERT_TRUE(result) << result.error().message;
        ASSERT_EQ(*result, 73);
    }
}

INSTANTIATE_TEST_SUITE_P(Fixups, SwiftTSD, ::testing::Values("no_fixup_chains", "fixup_chains"));
} // namespace
