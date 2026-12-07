// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

namespace
{

void check_callback(const char* name, int line)
{
    if (line != 0)
    {
        // Another callback may be blocked waiting for this one to make progress.
        std::fprintf(stderr, "%s failed at pthread-cond/main.c:%d\n", name, line);
        std::_Exit(EXIT_FAILURE);
    }
}

extern "C" void run_waiters(int (*worker)(int), int (*broadcaster)()) noexcept
{
    std::jthread first(
        [worker]
        {
            check_callback("worker 0", worker(0));
        });
    std::jthread second(
        [worker]
        {
            check_callback("worker 1", worker(1));
        });
    check_callback("broadcaster", broadcaster());
}

class PthreadCond : public ::testing::TestWithParam<const char*>
{
};

TEST_P(PthreadCond, RunsGuardBroadcastAndWaitersInsideGuestMain)
{
    using namespace logic_compat;
    const char* root = std::getenv("MACCOMPAT_PTHREAD_COND_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto guest = std::filesystem::path(root) / GetParam();
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    const std::array hooks{macho::host_function("_run_waiters", run_waiters)};
    hosts.push_back({"/usr/lib/libWaiterFixture.dylib", hooks});

    for (int launch = 0; launch < 2; ++launch)
    {
        SCOPED_TRACE(launch);
        const auto graph = macho::bind_graph(
            guest, guest.parent_path(), macho::AbsoluteInstallNames::under_provider_root, hosts);
        ASSERT_TRUE(graph) << graph.error().message;
        char name[] = "pthread-cond";
        char* arguments[] = {name, nullptr};
        const auto result = runtime::run_main(*graph, 1, arguments);
        ASSERT_TRUE(result) << result.error().message;
        ASSERT_EQ(*result, 0) << "guest check failed at pthread-cond/main.c:" << *result;
    }
}

INSTANTIATE_TEST_SUITE_P(Fixups, PthreadCond, ::testing::Values("classic", "chained"));

} // namespace
