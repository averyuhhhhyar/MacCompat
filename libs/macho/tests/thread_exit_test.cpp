// SPDX-License-Identifier: GPL-3.0-or-later
#include "../intel_tlv_storage.hpp"

#include <logic_compat/macho/thread_exit.hpp>

#include <array>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <latch>
#include <optional>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <pthread.h>

namespace
{
using logic_compat::macho::ThreadExitObserver;

// Test actions and their results live on the joining thread, beyond worker TLS destruction.
constinit thread_local const std::function<void()>* exit_action = nullptr;

void dispatch_action() noexcept
{
    (*exit_action)();
}

int check_key_exhaustion()
{
    std::vector<pthread_key_t> keys;
    pthread_key_t key;
    int error;
    while ((error = ::pthread_key_create(&key, nullptr)) == 0)
    {
        keys.push_back(key);
    }
    ThreadExitObserver unused(dispatch_action);
    unused.close();
    ThreadExitObserver observer(dispatch_action);
    if (error != EAGAIN || keys.empty() || !unused.arm_current_thread() ||
        observer.arm_current_thread() || ::pthread_key_delete(keys.back()) != 0)
    {
        return EXIT_FAILURE;
    }
    return observer.arm_current_thread() ? EXIT_SUCCESS : EXIT_FAILURE;
}

TEST(ThreadExitObserverDeathTest, UnusedLaunchRequiresNoKeyAndFailedArmCanRetry)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(check_key_exhaustion()), ::testing::ExitedWithCode(EXIT_SUCCESS), "");
}

int check_late_native_tlv(bool access_then_detach_in_observer)
{
    using logic_compat::macho::detail::IntelTlvStorage;
    const std::array source{std::byte{41}};
    IntelTlvStorage image(source, 1);
    ThreadExitObserver closed(dispatch_action);
    closed.close();
    ThreadExitObserver observer(dispatch_action);
    struct LateRead
    {
        IntelTlvStorage& image;
        ThreadExitObserver& observer;
        ThreadExitObserver& closed;
        std::byte value{};
        bool armed_before_read{};
        bool armed_after_read{};
        bool closed_result{};
    } read{image, observer, closed};
    pthread_key_t key;
    const auto late_read = [](void* argument)
    {
        auto& read = *static_cast<LateRead*>(argument);
        read.armed_before_read = read.observer.arm_current_thread();
        read.value = *static_cast<const std::byte*>(read.image.address(0));
        read.armed_after_read = read.observer.arm_current_thread();
        read.closed_result = read.closed.arm_current_thread();
    };
    if (::pthread_key_create(&key, late_read) != 0)
    {
        return EXIT_FAILURE;
    }
    int scheduled = -1;
    int callbacks = 0;
    const std::function<void()> action = [&]
    {
        if (++callbacks != 1)
        {
            return;
        }
        if (access_then_detach_in_observer)
        {
            IntelTlvStorage detached(source, 1);
            (void)detached.address(0);
        }
        // Install the host value here so its destructor runs later regardless of key order.
        scheduled = ::pthread_setspecific(key, &read);
    };
    std::jthread worker(
        [&]
        {
            exit_action = &action;
            EXPECT_TRUE(observer.arm_current_thread());
        });
    worker.join();
    const bool late_arm_results =
        !read.armed_before_read && !read.armed_after_read && read.closed_result;
    return ::pthread_key_delete(key) == 0 && scheduled == 0 && callbacks == 1 &&
                   read.value == source.front() && late_arm_results
               ? EXIT_SUCCESS
               : EXIT_FAILURE;
}

TEST(ThreadExitObserverDeathTest, LaterHostKeyCanMakeFirstTlvAccessAfterRegistryOnlyExit)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(check_late_native_tlv(false)), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "");
}

TEST(ThreadExitObserverDeathTest, LaterHostKeyCannotReviveTlvAccessedAndDetachedDuringExit)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(check_late_native_tlv(true)), ::testing::KilledBySignal(SIGABRT), "");
}

TEST(ThreadExitObserverTest, CallbackCanResolveExistingAndFirstUseTlvAndRearmOnce)
{
    struct ExitMutation
    {
        std::byte* value;
        ~ExitMutation()
        {
            *value = std::byte{99};
        }
    };

    ThreadExitObserver observer(dispatch_action);
    const std::array source{std::byte{41}};
    logic_compat::macho::detail::IntelTlvStorage image(source, 1);
    for (bool warm : {false, true})
    {
        int calls = 0;
        bool rearmed = false;
        std::byte* original = nullptr;
        bool same_address = false;
        std::byte observed{};
        const std::function<void()> action = [&]
        {
            ++calls;
            auto* current = static_cast<std::byte*>(image.address(0));
            observed = *current;
            same_address = (!warm || current == original) && current == image.address(0);
            rearmed = observer.arm_current_thread();
        };
        std::jthread worker(
            [&]
            {
                if (warm)
                {
                    original = static_cast<std::byte*>(image.address(0));
                    thread_local ExitMutation mutation{original};
                }
                exit_action = &action;
                EXPECT_TRUE(observer.arm_current_thread());
                EXPECT_TRUE(observer.arm_current_thread());
            });
        worker.join();
        EXPECT_EQ(calls, 1);
        EXPECT_TRUE(same_address);
        EXPECT_EQ(observed, warm ? std::byte{99} : source.front());
        EXPECT_TRUE(rearmed);
    }
}

TEST(ThreadExitObserverTest, OldArmingCannotDispatchToNewObserverAtSameAddress)
{
    std::optional<ThreadExitObserver> observer(std::in_place, dispatch_action);
    bool called = false;
    const std::function<void()> action = [&]
    {
        called = true;
    };
    std::latch armed(1), finish(1);
    std::jthread worker(
        [&]
        {
            exit_action = &action;
            EXPECT_TRUE(observer->arm_current_thread());
            armed.count_down();
            finish.wait();
        });
    armed.wait();
    observer.emplace(dispatch_action);
    finish.count_down();
    worker.join();
    EXPECT_FALSE(called);
}

TEST(ThreadExitObserverTest, CloseDisarmsNewThreadsAndWaitsForReentrantCallback)
{
    ThreadExitObserver observer(dispatch_action);
    std::latch in_callback(1), finish(1);
    bool rearmed = false;
    const std::function<void()> action = [&]
    {
        in_callback.count_down();
        finish.wait();
        rearmed = observer.arm_current_thread();
    };
    std::jthread worker(
        [&]
        {
            exit_action = &action;
            EXPECT_TRUE(observer.arm_current_thread());
        });
    in_callback.wait();
    std::atomic<bool> closed{false};
    std::jthread closer(
        [&]
        {
            observer.close();
            closed = true;
        });

    // A skipped callback proves close reached the disarm point, without assuming scheduling.
    bool called;
    const std::function<void()> probe_action = [&]
    {
        called = true;
    };
    do
    {
        called = false;
        std::jthread probe(
            [&]
            {
                exit_action = &probe_action;
                EXPECT_TRUE(observer.arm_current_thread());
            });
    } while (called);
    EXPECT_FALSE(closed.load());
    finish.count_down();
    closer.join();
    worker.join();
    EXPECT_TRUE(rearmed);
    observer.close();
}

} // namespace
