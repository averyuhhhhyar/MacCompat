// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <semaphore>
#include <vector>

#include <gtest/gtest.h>
#include <pthread.h>

namespace
{

constexpr auto timeout = std::chrono::seconds(5);
constinit thread_local int exiting_index = -1;

void check(const char* operation, int error)
{
    if (error != 0)
    {
        std::fprintf(stderr, "pthread-key: %s: %d\n", operation, error);
        std::_Exit(EXIT_FAILURE);
    }
}

extern "C" int exiting_worker() noexcept
{
    check("destructor outside native worker exit", exiting_index == -1);
    return exiting_index;
}

struct Worker
{
    int index;
    int (*prepare)(int);
    int (*finish)(int);
    std::binary_semaphore ready{0};
    std::binary_semaphore resume{0};
    pthread_t thread{};
};

void* run_worker(void* argument) noexcept
{
    auto& worker = *static_cast<Worker*>(argument);
    check("prepare failed at main.c line", worker.prepare(worker.index));
    worker.ready.release();
    check("timed out waiting for replacement key", !worker.resume.try_acquire_for(timeout));
    check("finish failed at main.c line", worker.finish(worker.index));
    exiting_index = worker.index;
    return nullptr;
}

extern "C" void run_workers(int (*prepare)(int), int (*replace_key)(), int (*finish)(int)) noexcept
{
    std::array<Worker, 2> workers{{{0, prepare, finish}, {1, prepare, finish}}};
    for (auto& worker : workers)
    {
        check("pthread_create", pthread_create(&worker.thread, nullptr, run_worker, &worker));
    }
    for (auto& worker : workers)
    {
        check("timed out waiting for worker", !worker.ready.try_acquire_for(timeout));
    }
    check("replace_key failed at main.c line", replace_key());
    for (auto& worker : workers)
    {
        worker.resume.release();
    }

    timespec deadline{};
    check("clock_gettime", clock_gettime(CLOCK_REALTIME, &deadline));
    deadline.tv_sec += timeout.count();
    for (auto& worker : workers)
    {
        check("pthread_timedjoin_np", pthread_timedjoin_np(worker.thread, nullptr, &deadline));
    }
}

class PthreadKey : public ::testing::TestWithParam<const char*>
{
};

TEST_P(PthreadKey, RunsGuestDestructorsOnExitingWorkers)
{
    using namespace logic_compat;
    const auto* root = std::getenv("MACCOMPAT_PTHREAD_KEY_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto guest = std::filesystem::path(root) / GetParam();
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    const std::array hooks{macho::host_function("_run_workers", run_workers),
                           macho::host_function("_exiting_worker", exiting_worker)};
    hosts.push_back({"/usr/lib/libKeyFixture.dylib", hooks});

    for (int launch = 0; launch < 2; ++launch)
    {
        SCOPED_TRACE(launch);
        const auto graph = macho::bind_graph(
            guest, guest.parent_path(), macho::AbsoluteInstallNames::under_provider_root, hosts);
        ASSERT_TRUE(graph) << graph.error().message;
        char name[] = "pthread-key";
        char* arguments[] = {name, nullptr};
        const auto result = runtime::run_main(*graph, 1, arguments);
        ASSERT_TRUE(result) << result.error().message;
        ASSERT_EQ(*result, ('D' << 8) | 'd')
            << "guest check failed at pthread-key/main.c:" << *result;
    }
}

INSTANTIATE_TEST_SUITE_P(Fixups, PthreadKey, ::testing::Values("classic", "chained"));

} // namespace
