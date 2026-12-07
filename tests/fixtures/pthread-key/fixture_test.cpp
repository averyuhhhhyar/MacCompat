// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <atomic>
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
constexpr auto shutdown_timeout = std::chrono::seconds(2);
constinit thread_local int exiting_index = -1;

void check(const char* operation, int error)
{
    if (error != 0)
    {
        std::fprintf(stderr, "pthread-key: %s: %d\n", operation, error);
        std::_Exit(EXIT_FAILURE);
    }
}

auto join_deadline(std::chrono::seconds wait) -> timespec
{
    timespec deadline{};
    check("clock_gettime", clock_gettime(CLOCK_REALTIME, &deadline));
    deadline.tv_sec += wait.count();
    return deadline;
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

    const auto deadline = join_deadline(timeout);
    for (auto& worker : workers)
    {
        check("pthread_timedjoin_np", pthread_timedjoin_np(worker.thread, nullptr, &deadline));
    }
}

struct ShutdownWorker
{
    std::binary_semaphore entered{0};
    std::binary_semaphore handler_ran{0};
    std::atomic<int> handlers_run{0};
    std::atomic<bool> received_second{false};
    pthread_t thread{};
    int (*install)(void*) = nullptr;
};

// The launcher supplies the worker's context through its host hook.
thread_local ShutdownWorker* shutdown_worker = nullptr;

extern "C" void start_shutdown_worker(int (*install)(void*)) noexcept
{
    auto& worker = *shutdown_worker;
    worker.install = install;
    const auto start = [](void* context) -> void*
    {
        auto& worker = *static_cast<ShutdownWorker*>(context);
        check("install shutdown key", worker.install(&worker));
        return nullptr;
    };
    check("pthread_create", pthread_create(&worker.thread, nullptr, start, &worker));
    check("shutdown destructor did not enter before main returned",
          !worker.entered.try_acquire_for(shutdown_timeout));
}

extern "C" void await_exit_handler(void* context, int number) noexcept
{
    auto& worker = *static_cast<ShutdownWorker*>(context);
    check("unexpected handler number", number != 1 && number != 2);
    if (number == 1)
    {
        worker.entered.release();
    }
    if (!worker.handler_ran.try_acquire_for(shutdown_timeout))
    {
        check("shutdown destructor timed out waiting for exit handler", number);
    }
    if (number == 2)
    {
        worker.received_second = true;
    }
}

extern "C" void signal_exit_handler(void* context, int number) noexcept
{
    auto& worker = *static_cast<ShutdownWorker*>(context);
    check("unexpected shutdown handler order", number != ++worker.handlers_run);
    worker.handler_ran.release();
}

class PthreadKey : public ::testing::TestWithParam<const char*>
{
  protected:
    void run_guest(const char* scenario, int expected_status, ShutdownWorker* worker = nullptr);
};

void PthreadKey::run_guest(const char* scenario, int expected_status, ShutdownWorker* worker)
{
    using namespace logic_compat;
    const auto* root = std::getenv("MACCOMPAT_PTHREAD_KEY_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto guest = std::filesystem::path(root) / GetParam() / scenario;
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    const std::array hooks{macho::host_function("_run_workers", run_workers),
                           macho::host_function("_exiting_worker", exiting_worker),
                           macho::host_function("_start_shutdown_worker", start_shutdown_worker),
                           macho::host_function("_await_exit_handler", await_exit_handler),
                           macho::host_function("_signal_exit_handler", signal_exit_handler)};
    hosts.push_back({"/usr/lib/libKeyFixture.dylib", hooks});

    const auto graph = macho::bind_graph(guest, guest.parent_path(),
                                         macho::AbsoluteInstallNames::under_provider_root, hosts);
    ASSERT_TRUE(graph) << graph.error().message;
    char name[] = "pthread-key";
    char* arguments[] = {name, nullptr};
    shutdown_worker = worker;
    const auto result = runtime::run_main(*graph, 1, arguments);
    shutdown_worker = nullptr;
    if (worker)
    {
        EXPECT_EQ(worker->handlers_run.load(), 2);
        EXPECT_TRUE(worker->received_second.load());
        if (worker->install)
        {
            const auto deadline = join_deadline(shutdown_timeout);
            check("shutdown pthread_timedjoin_np",
                  pthread_timedjoin_np(worker->thread, nullptr, &deadline));
        }
    }
    ASSERT_TRUE(result) << result.error().message;
    ASSERT_EQ(*result, expected_status)
        << "guest check failed at pthread-key/" << scenario << ".c:" << *result;
}

TEST_P(PthreadKey, RunsGuestDestructorsOnExitingWorkers)
{
    for (int launch = 0; launch < 2; ++launch)
    {
        SCOPED_TRACE(launch);
        ASSERT_NO_FATAL_FAILURE(run_guest("main", ('D' << 8) | 'd'));
    }
}

TEST_P(PthreadKey, DrainsProcessExitHandlersWhileKeyDestructorWaits)
{
    ShutdownWorker worker;
    run_guest("shutdown", 0, &worker);
}

INSTANTIATE_TEST_SUITE_P(Fixups, PthreadKey, ::testing::Values("classic", "chained"));

} // namespace
