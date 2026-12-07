// SPDX-License-Identifier: GPL-3.0-or-later
#include "../intel_tlv_storage.hpp"

#include <logic_compat/macho/thread_exit.hpp>

#include <array>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <source_location>
#include <string_view>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <pthread.h>
#include <unistd.h>

namespace logic_compat::macho::detail
{
struct IntelTlvStorageTestAccess
{
    static bool has_thread_records(const IntelTlvStorage& image)
    {
        return !image.threads_.empty();
    }
};
} // namespace logic_compat::macho::detail

namespace
{
using logic_compat::macho::ThreadExitObserver;
using logic_compat::macho::detail::IntelTlvStorage;
using logic_compat::macho::detail::IntelTlvStorageTestAccess;
using namespace std::string_view_literals;

constexpr int final_pass = PTHREAD_DESTRUCTOR_ITERATIONS;
static_assert(final_pass == 4, "the scenario arguments below name glibc's destructor passes");

// The template starts one byte past a 64-byte boundary.
alignas(64) constexpr std::array source{std::byte{0}, std::byte{41}, std::byte{42}};
constexpr auto fixed_template = std::span(source).subspan(1);

pthread_key_t driver;
int observer_calls = 0;
std::optional<ThreadExitObserver> observer;

void require(bool condition, std::source_location where = std::source_location::current())
{
    if (!condition)
    {
        std::fprintf(stderr, "%s:%u: scenario check failed\n", where.file_name(), where.line());
        std::_Exit(EXIT_FAILURE);
    }
}

// Arm the observer, then leave a native key whose destructor runs after the exit hook.
void enter_exit_scenario(void (*destructor)(void*), bool worker)
{
    // The library creates its key with the first image; the driver's key then follows it.
    (void)IntelTlvStorage(fixed_template, 64);
    observer.emplace(
        []() noexcept
        {
            ++observer_calls;
        });
    require(::pthread_key_create(&driver, destructor) == 0);
    const auto arm = []
    {
        require(observer->arm_current_thread() && ::pthread_setspecific(driver, &driver) == 0);
    };
    if (worker)
    {
        std::thread(arm).join();
        return;
    }
    arm();
}

bool on_worker;
int first_access;
int pass = 0;
int first_access_pass = 0;
std::byte* late_base = nullptr;
std::optional<IntelTlvStorage> image;

std::byte* late_address()
{
    auto* base = static_cast<std::byte*>(image->address(0));
    require(reinterpret_cast<uptr>(base) % 64 == 1);
    require(image->address(0) == base && image->address(1) == base + 1);
    require(!IntelTlvStorageTestAccess::has_thread_records(*image));
    return base;
}

int last_driven_pass()
{
    // ThreadSanitizer retires a worker's runtime state during its final pass and crashes in
    // destructors that follow, so a worker's driver stops one pass earlier.
    return on_worker ? final_pass - 1 : final_pass;
}

void late_pass(void*)
{
    ++pass;
    require(observer_calls == 1 && !observer->arm_current_thread());
    if (pass >= first_access)
    {
        auto* base = late_address();
        if (!late_base)
        {
            require(base[0] == source[1] && base[1] == source[2]);
            late_base = base;
            first_access_pass = pass;
            base[0] = std::byte{17};
        }
        require(base == late_base && base[0] == std::byte{17} && base[1] == source[2]);
        if (pass == last_driven_pass())
        {
            // A new image at the same address must not inherit the old image's bytes.
            image.emplace(fixed_template, 64);
            const auto* fresh = late_address();
            require(fresh != late_base && fresh[0] == source[1] && fresh[1] == source[2]);
        }
        require(observer_calls == 1 && !observer->arm_current_thread());
    }
    // The initial thread also leaves a value on the final pass; glibc must drop it uncalled.
    if (!on_worker || pass < last_driven_pass())
    {
        require(::pthread_setspecific(driver, &driver) == 0);
    }
}

void verify_late_passes()
{
    require(pass == last_driven_pass() && first_access_pass == first_access);
    require(observer_calls == 1 && !IntelTlvStorageTestAccess::has_thread_records(*image));
}

int run_late_scenario(bool worker, int first)
{
    on_worker = worker;
    first_access = first;
    image.emplace(fixed_template, 64);
    if (worker)
    {
        enter_exit_scenario(late_pass, true);
        verify_late_passes();
        return EXIT_SUCCESS;
    }
    enter_exit_scenario(late_pass, false);
    require(std::atexit(verify_late_passes) == 0);
    ::pthread_exit(nullptr);
}

// Mirrors LateStorage in intel_tlv_storage.cpp: at most 8 images in 4096 bytes laid out from
// a page boundary. Template bytes and the padding before each template count against the budget.
usize fill_alignment = 1;
usize fill_prefix = 0;
std::vector<usize> fill_sizes;
std::array<std::optional<IntelTlvStorage>, 16> fill_images;
bool filled = false;

void fill_pass(void*)
{
    alignas(4096) static constexpr std::array<std::byte, 3 * 4096> zeros{};
    require(observer_calls == 1);
    uptr end = 0;
    for (usize index = 0; index < fill_sizes.size(); ++index)
    {
        const usize size = fill_sizes[index];
        auto& late =
            fill_images[index].emplace(std::span(zeros).subspan(fill_prefix, size), fill_alignment);
        auto* base = static_cast<std::byte*>(late.address(0));
        require(reinterpret_cast<uptr>(base) % fill_alignment == fill_prefix);
        require(reinterpret_cast<uptr>(base) >= end && late.address(size - 1) == base + size - 1);
        base[size - 1] = std::byte{1};
        end = reinterpret_cast<uptr>(base) + size;
    }
    filled = true;
}

int run_fill_scenario(std::span<char*> layout)
{
    fill_alignment = std::strtoul(layout[0], nullptr, 10);
    fill_prefix = std::strtoul(layout[1], nullptr, 10);
    for (const char* size : layout.subspan(2))
    {
        fill_sizes.push_back(std::strtoul(size, nullptr, 10));
    }
    require(fill_sizes.size() <= fill_images.size());
    enter_exit_scenario(fill_pass, false);
    require(std::atexit(
                []
                {
                    require(filled && observer_calls == 1);
                }) == 0);
    ::pthread_exit(nullptr);
}

[[noreturn]] void run_scenario(std::vector<const char*> arguments)
{
    arguments.insert(arguments.begin(), "/proc/self/exe");
    arguments.push_back(nullptr);
    ::execv(arguments.front(), const_cast<char* const*>(arguments.data()));
    std::_Exit(EXIT_FAILURE);
}

TEST(IntelTlvFinalPassDeathTest, InitialThreadKeepsEarlierPassStorageThroughFinalPass)
{
    EXPECT_EXIT(run_scenario({"late", "initial", "2"}), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "");
}

TEST(IntelTlvFinalPassDeathTest, InitialThreadFirstAccessOnFinalPassLeavesNoThreadRecord)
{
    EXPECT_EXIT(run_scenario({"late", "initial", "4"}), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "");
}

TEST(IntelTlvFinalPassDeathTest, WorkerThreadKeepsLateStorageAcrossPasses)
{
    EXPECT_EXIT(run_scenario({"late", "worker", "2"}), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

TEST(IntelTlvFinalPassDeathTest, ArenaHoldsExactlyItsByteCapacity)
{
    EXPECT_EXIT(run_scenario({"fill", "1", "0", "4096"}), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "");
    EXPECT_EXIT(run_scenario({"fill", "1", "0", "4096", "1"}), ::testing::KilledBySignal(SIGABRT),
                "");
    EXPECT_EXIT(run_scenario({"fill", "1", "0", "4097"}), ::testing::KilledBySignal(SIGABRT), "");
}

TEST(IntelTlvFinalPassDeathTest, ArenaCapacityDoesNotDependOnAlignmentOrItsOwnAddress)
{
    EXPECT_EXIT(run_scenario({"fill", "4096", "0", "4096"}),
                ::testing::ExitedWithCode(EXIT_SUCCESS), "");
    EXPECT_EXIT(run_scenario({"fill", "4096", "1", "4095"}),
                ::testing::ExitedWithCode(EXIT_SUCCESS), "");
    EXPECT_EXIT(run_scenario({"fill", "4096", "4095", "1"}),
                ::testing::ExitedWithCode(EXIT_SUCCESS), "");
    EXPECT_EXIT(run_scenario({"fill", "4096", "1", "4096"}), ::testing::KilledBySignal(SIGABRT),
                "");
    // The second image's base must again be one byte past a 64-byte boundary: 4033 fits.
    EXPECT_EXIT(run_scenario({"fill", "64", "1", "4032", "1"}),
                ::testing::ExitedWithCode(EXIT_SUCCESS), "");
    EXPECT_EXIT(run_scenario({"fill", "64", "1", "4033", "1"}), ::testing::KilledBySignal(SIGABRT),
                "");
}

TEST(IntelTlvFinalPassDeathTest, ArenaHoldsExactlyItsImageCapacity)
{
    EXPECT_EXIT(run_scenario({"fill", "1", "0", "1", "1", "1", "1", "1", "1", "1", "1"}),
                ::testing::ExitedWithCode(EXIT_SUCCESS), "");
    EXPECT_EXIT(run_scenario({"fill", "1", "0", "1", "1", "1", "1", "1", "1", "1", "1", "1"}),
                ::testing::KilledBySignal(SIGABRT), "");
}

} // namespace

// pthread_exit unwinds the initial thread, which GoogleTest's catch-all handlers would stop,
// so each scenario runs as this program's own main in a child process.
int main(int argc, char** argv)
{
    const std::span arguments(argv, static_cast<usize>(argc));
    if (argc == 4 && arguments[1] == "late"sv)
    {
        return run_late_scenario(arguments[2] == "worker"sv, std::atoi(arguments[3]));
    }
    if (argc > 4 && arguments[1] == "fill"sv)
    {
        return run_fill_scenario(arguments.subspan(2));
    }
    ::testing::InitGoogleTest(&argc, argv);
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    return RUN_ALL_TESTS();
}
