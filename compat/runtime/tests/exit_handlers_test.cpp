// SPDX-License-Identifier: GPL-3.0-or-later
#include "../exit_handlers.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <thread>

#include <gtest/gtest.h>

namespace logic_compat::runtime
{
namespace
{

void count_call(void* argument)
{
    ++*static_cast<std::atomic<int>*>(argument);
}

TEST(GuestExitScopeTest, DrainsEachLaunchAndRejectsRegistrationsBetweenLaunches)
{
    std::atomic<int> calls{0};
    for (int launch = 1; launch <= 2; ++launch)
    {
        EXPECT_NE(guest_cxa_atexit(count_call, &calls, nullptr), 0);
        {
            GuestExitScope scope;
            ASSERT_EQ(guest_cxa_atexit(count_call, &calls, nullptr), 0);
            EXPECT_EQ(calls.load(), launch - 1);
        }
        EXPECT_EQ(calls.load(), launch);
    }
    guest_cxa_finalize(nullptr);
    EXPECT_EQ(calls.load(), 2);
}

struct ConcurrentExit
{
    std::latch worker_entered{1};
    std::latch close_entered{1};
    std::latch nested_ran{1};
    std::atomic<int> registration{-1};
    std::atomic<int> nested_calls{0};
};

void finish_nested_call(void* argument)
{
    auto& state = *static_cast<ConcurrentExit*>(argument);
    if (++state.nested_calls == 1)
    {
        state.nested_ran.count_down();
    }
}

void register_from_worker(void* argument)
{
    auto& state = *static_cast<ConcurrentExit*>(argument);
    state.worker_entered.count_down();
    state.close_entered.wait();
    // The worker is finalizing a specific DSO; only scope close drains this registration.
    state.registration = guest_cxa_atexit(finish_nested_call, &state, nullptr);
    if (state.registration == 0)
    {
        state.nested_ran.wait();
    }
}

TEST(GuestExitScopeTest, CloseDrainsRegistrationMadeByAnInFlightDestructor)
{
    ConcurrentExit state;
    int worker_dso{};
    std::jthread worker;
    {
        GuestExitScope scope;
        const auto signal_close = [](void* argument)
        {
            static_cast<std::latch*>(argument)->count_down();
        };
        ASSERT_EQ(guest_cxa_atexit(signal_close, &state.close_entered, nullptr), 0);
        ASSERT_EQ(guest_cxa_atexit(register_from_worker, &state, &worker_dso), 0);
        worker = std::jthread(guest_cxa_finalize, &worker_dso);
        state.worker_entered.wait();
    }
    EXPECT_EQ(state.registration.load(), 0);
    EXPECT_EQ(state.nested_calls.load(), 1);
}

void register_late_guest_handler()
{
    std::fputs("native ", stderr);
    const auto late = [](void*)
    {
        std::fputs("late\n", stderr);
    };
    if (guest_cxa_atexit(late, nullptr, nullptr) != 0)
    {
        std::_Exit(EXIT_FAILURE);
    }
}

TEST(GuestExitScopeDeathTest, NativeExitDrainsGuestCallbacksAndRearmsAfterLateRegistration)
{
    // A fresh process gives the native handler a known position before the first guest hook.
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            if (std::atexit(register_late_guest_handler) != 0)
            {
                std::_Exit(EXIT_FAILURE);
            }
            GuestExitScope scope;
            const auto first = [](void*)
            {
                std::fputs("first ", stderr);
            };
            if (guest_cxa_atexit(first, nullptr, nullptr) != 0)
            {
                std::_Exit(EXIT_FAILURE);
            }
            std::exit(EXIT_SUCCESS);
        },
        ::testing::ExitedWithCode(EXIT_SUCCESS), "first native late");
}

} // namespace
} // namespace logic_compat::runtime
