// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/dispatch/dispatch_bridge.h>

#include <gtest/gtest.h>

namespace
{

TEST(DispatchBridge, ForwardsAnOncePredicateAndContext)
{
    intptr_t predicate = 0;
    int calls = 0;
    const auto callback = [](void* context)
    {
        ++*static_cast<int*>(context);
    };
    logic_compat_dispatch_once_f(&predicate, &calls, callback);
    logic_compat_dispatch_once_f(&predicate, &calls, callback);
    EXPECT_EQ(calls, 1);
}

TEST(DispatchBridge, RejectsTimersOutsideTheSupportedMainQueueSubset)
{
    const auto* queue = logic_compat_dispatch_main_queue();
    const auto* type = logic_compat_dispatch_timer_type();
    ASSERT_NE(queue, nullptr);
    ASSERT_NE(type, nullptr);
    EXPECT_EQ(logic_compat_dispatch_source_create(type, 0, 0, nullptr), nullptr);
    EXPECT_EQ(logic_compat_dispatch_source_create(type, 1, 0, queue), nullptr);
    EXPECT_EQ(logic_compat_dispatch_source_create(nullptr, 0, 0, queue), nullptr);
}

} // namespace
