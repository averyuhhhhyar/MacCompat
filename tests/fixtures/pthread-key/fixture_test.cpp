// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <semaphore>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <pthread.h>
#include <unistd.h>

namespace
{
using namespace logic_compat;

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

auto join_deadline(std::chrono::seconds wait, clockid_t clock = CLOCK_REALTIME) -> timespec
{
    timespec deadline{};
    check("clock_gettime", clock_gettime(clock, &deadline));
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
    check("worker prepare failed at guest line", worker.prepare(worker.index));
    worker.ready.release();
    check("timed out waiting to resume worker", !worker.resume.try_acquire_for(timeout));
    check("worker finish failed at guest line", worker.finish(worker.index));
    exiting_index = worker.index;
    return nullptr;
}

extern "C" void run_workers(int (*prepare)(int), int (*while_parked)(), int (*finish)(int)) noexcept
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
    check("parked-worker check failed at guest line", while_parked());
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

// One fresh process per encoding: the initial thread can still execute instrumented guest
// calls after the sanitizer's own worker key would have run on the fourth scan.
static_assert(PTHREAD_DESTRUCTOR_ITERATIONS == 4);
struct FinalPass
{
    pthread_t initial{};
    pthread_key_t key{};
    std::binary_semaphore ready{0};
    std::binary_semaphore observed{0};
    int (*observe)() = nullptr;
    int passes = 0;
} final_pass;

extern "C" void run_final_pass_worker(int (*observe)()) noexcept
{
    const auto destroy = [](void* context)
    {
        auto& worker = *static_cast<FinalPass*>(context);
        if (++worker.passes < PTHREAD_DESTRUCTOR_ITERATIONS)
        {
            check("rearm final-pass key", pthread_setspecific(worker.key, context));
            return;
        }
        check("final-pass observation failed at guest line", worker.observe());
        worker.observed.release();
    };

    // glibc scans keys in ascending order. Hold lower free slots until we own the last
    // slot, so the runtime's already-allocated observer key has been passed on this scan.
    std::vector<pthread_key_t> held;
    for (;;)
    {
        check("allocate final-pass key", pthread_key_create(&final_pass.key, destroy));
        if (final_pass.key == PTHREAD_KEYS_MAX - 1)
        {
            break;
        }
        held.push_back(final_pass.key);
    }
    for (const auto key : held)
    {
        check("release lower key slot", pthread_key_delete(key));
    }

    final_pass.observe = observe;
    final_pass.ready.release();
    check("missing final-pass callback", !final_pass.observed.try_acquire_for(timeout));
    const auto deadline = join_deadline(timeout, CLOCK_MONOTONIC);
    check("join initial thread",
          pthread_clockjoin_np(final_pass.initial, nullptr, CLOCK_MONOTONIC, &deadline));
    check("missing final native destructor pass",
          final_pass.passes != PTHREAD_DESTRUCTOR_ITERATIONS);
    check("delete final-pass key", pthread_key_delete(final_pass.key));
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

auto bind_guest(const std::filesystem::path& guest, std::span<const macho::HostSymbol> hooks)
    -> std::expected<macho::BoundGraph, macho::ParseError>
{
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    hosts.push_back({"/usr/lib/libKeyFixture.dylib", hooks});
    return macho::bind_graph(guest, guest.parent_path(),
                             macho::AbsoluteInstallNames::under_provider_root, hosts);
}

auto launch_guest(const macho::BoundGraph& graph) -> std::expected<int, macho::ParseError>
{
    char name[] = "pthread-key";
    char* arguments[] = {name, nullptr};
    return runtime::run_main(graph, 1, arguments);
}

void run_final_pass_process(char* path)
{
    final_pass.initial = pthread_self();
    const auto launch = [](void* argument) -> void*
    {
        const std::array hooks{
            macho::host_function("_run_final_pass_worker", run_final_pass_worker)};
        const auto status =
            bind_guest(static_cast<const char*>(argument), hooks).and_then(launch_guest);
        if (!status)
        {
            check(status.error().message.c_str(), 1);
        }
        check("final-pass guest failed at line", *status);
        std::fprintf(stderr, "guest checks passed after native pass %d\n", final_pass.passes);
        std::exit(EXIT_SUCCESS);
    };
    pthread_t launcher;
    check("create guest launcher", pthread_create(&launcher, nullptr, launch, path));
    check("launcher did not arm final-pass key", !final_pass.ready.try_acquire_for(timeout));
    check("arm initial thread's final-pass key", pthread_setspecific(final_pass.key, &final_pass));
    pthread_exit(nullptr);
}

class PthreadKey : public ::testing::TestWithParam<const char*>
{
  protected:
    void run_guest(const char* scenario, int expected_status, ShutdownWorker* worker = nullptr);

    std::array<std::uint32_t, 3> previous_identity_names{};
};

void PthreadKey::run_guest(const char* scenario, int expected_status, ShutdownWorker* worker)
{
    const auto* root = std::getenv("MACCOMPAT_PTHREAD_KEY_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto guest = std::filesystem::path(root) / GetParam() / scenario;
    const std::array hooks{macho::host_function("_run_workers", run_workers),
                           macho::host_function("_exiting_worker", exiting_worker),
                           macho::host_function("_start_shutdown_worker", start_shutdown_worker),
                           macho::host_function("_await_exit_handler", await_exit_handler),
                           macho::host_function("_signal_exit_handler", signal_exit_handler),
                           macho::HostSymbol{"_previous_identity_names",
                                             reinterpret_cast<uptr>(previous_identity_names.data()),
                                             sizeof(previous_identity_names)}};
    const auto graph = bind_guest(guest, hooks);
    ASSERT_TRUE(graph) << graph.error().message;
    shutdown_worker = worker;
    const auto result = launch_guest(*graph);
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

TEST_P(PthreadKey, MapsLiveThreadIdentitiesAndRetiresTheirNames)
{
    for (int launch = 0; launch < 2; ++launch)
    {
        SCOPED_TRACE(launch);
        ASSERT_NO_FATAL_FAILURE(run_guest("identity", 0));
        for (const auto name : previous_identity_names)
        {
            ASSERT_NE(name, 0U);
        }
    }
}

TEST_P(PthreadKey, RetiresIdentityFirstObservedOnFinalNativeDestructorPass)
{
    const auto* root = std::getenv("MACCOMPAT_PTHREAD_KEY_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto guest = std::filesystem::path(root) / GetParam() / "final-pass";
    EXPECT_EXIT(
        {
            execl("/proc/self/exe", "pthread-key", "--final-pass", guest.c_str(), nullptr);
            std::_Exit(EXIT_FAILURE);
        },
        ::testing::ExitedWithCode(EXIT_SUCCESS), "guest checks passed after native pass 4");
}

INSTANTIATE_TEST_SUITE_P(Fixups, PthreadKey, ::testing::Values("classic", "chained"));

} // namespace

int main(int argc, char** argv)
{
    if (argc == 3 && std::string_view(argv[1]) == "--final-pass")
    {
        run_final_pass_process(argv[2]);
    }
    // The threadsafe death-test re-exec does not search PATH for a bare argv[0].
    static char self_exe[] = "/proc/self/exe";
    if (argc > 0 && std::string_view(argv[0]).find('/') == std::string_view::npos)
    {
        argv[0] = self_exe;
    }
    ::testing::InitGoogleTest(&argc, argv);
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    return RUN_ALL_TESTS();
}
