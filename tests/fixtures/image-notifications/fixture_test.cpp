// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/objc/image_notifications.hpp>
#include <logic_compat/runtime/launch.hpp>

#include <atomic>
#include <barrier>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat;
using namespace objc::darwin;
using Header = const std::byte*;
using Event = std::pair<char, Header>;

auto bind_fixture(const char* filename = "Notify")
{
    const char* guest = std::getenv("MACCOMPAT_NOTIFICATION_GUEST");
    if (!guest)
    {
        throw std::runtime_error("missing notification fixture path");
    }
    const auto path = std::filesystem::path(guest).parent_path() / filename;
    return macho::bind_graph(path, path.parent_path(),
                             macho::AbsoluteInstallNames::under_provider_root,
                             runtime::host_images());
}

TEST(ImageNotifications, RelaunchAfterCommitFailureAndNormalTeardown)
{
    const auto invalid = bind_fixture("Invalid");
    ASSERT_TRUE(invalid) << invalid.error().message;
    char name[] = "NotificationFixture";
    char* argv[]{name, nullptr};
    // The observer dylib has installed its five functions before main's malformed class list.
    const auto failed = runtime::run_main(*invalid, 1, argv);
    ASSERT_FALSE(failed);
    EXPECT_EQ(failed.error().code, macho::ErrorCode::malformed);

    const auto first = bind_fixture("Repeat");
    const auto second = bind_fixture("Repeat");
    ASSERT_TRUE(first) << first.error().message;
    ASSERT_TRUE(second) << second.error().message;
    for (const auto* graph : {&*first, &*second})
    {
        const auto result = runtime::run_main(*graph, 1, argv);
        ASSERT_TRUE(result) << result.error().message;
        EXPECT_EQ(*result, 73);
    }
    const auto calls = first->find_export("_calls");
    ASSERT_TRUE(calls && *calls);
    EXPECT_EQ(*reinterpret_cast<const unsigned*>(*calls), 1U);
}

std::size_t image(const macho::BoundGraph& graph, const char* filename)
{
    const auto& images = graph.graph().images;
    for (std::size_t i = 0; i < images.size(); ++i)
    {
        if (images[i].path.filename() == filename)
        {
            return i;
        }
    }
    throw std::runtime_error(filename);
}

std::vector<Event> events;
Header early, later;

void nested_registration(Header header)
{
    events.emplace_back('A', header);
    if (header == early)
    {
        add_load_image_function(
            [](Header h)
            {
                events.emplace_back('B', h);
            });
    }
    if (header == later)
    {
        add_load_image_function(
            [](Header h)
            {
                events.emplace_back('C', h);
            });
    }
}

TEST(ImageNotifications, NestedReplayAndLaterDeliveryFollowCompletedRegistrationOrder)
{
    const auto graph = bind_fixture();
    ASSERT_TRUE(graph) << graph.error().message;
    const auto first = image(*graph, "early.dylib");
    const auto blank = image(*graph, "blank.dylib");
    const auto custom = image(*graph, "custom.dylib");
    early = graph->image_header(first);
    later = graph->image_header(blank);
    const auto unusual = graph->image_header(custom);
    ASSERT_TRUE(early && later && unusual);
    events.clear();
    {
        const ImageNotificationScope scope(*graph);
        ASSERT_TRUE(register_image(*graph, first));
        add_load_image_function(nested_registration);
        ASSERT_TRUE(register_image(*graph, blank));
        ASSERT_TRUE(register_image(*graph, custom));
        ASSERT_TRUE(register_image(*graph, image(*graph, "unmarked.dylib")));
        add_load_image_function(
            [](Header h)
            {
                events.emplace_back('D', h);
            });
        const std::vector<Event> expected{{'A', early},   {'B', early},   {'B', later},
                                          {'A', later},   {'C', early},   {'C', later},
                                          {'B', unusual}, {'A', unusual}, {'C', unusual},
                                          {'D', early},   {'D', later}};
        EXPECT_EQ(events, expected);
    }
    events.clear();
    add_load_image_function(nested_registration);
    const ImageNotificationScope next(*graph);
    add_load_image_function(
        [](Header h)
        {
            events.emplace_back('N', h);
        });
    EXPECT_TRUE(events.empty());
    ASSERT_TRUE(register_image(*graph, blank));
    EXPECT_EQ(events, (std::vector<Event>{{'N', later}}));
}

std::atomic<unsigned> in_callback, overlapped, early_calls, later_calls;

void count_delivery(Header header)
{
    if (in_callback.fetch_add(1) != 0)
    {
        ++overlapped;
    }
    if (header == early)
    {
        ++early_calls;
    }
    if (header == later)
    {
        ++later_calls;
    }
    --in_callback;
}

TEST(ImageNotifications, RegistrationsRacingCommitReceiveEachHeaderOncePerRegistration)
{
    const auto graph = bind_fixture();
    ASSERT_TRUE(graph) << graph.error().message;
    const auto first = image(*graph, "early.dylib");
    const auto blank = image(*graph, "blank.dylib");
    early = graph->image_header(first);
    later = graph->image_header(blank);
    ASSERT_TRUE(early && later);
    const ImageNotificationScope scope(*graph);
    ASSERT_TRUE(register_image(*graph, first));
    constexpr unsigned workers = 8;
    std::barrier start(workers + 1);
    early_calls = later_calls = overlapped = 0;
    {
        std::vector<std::jthread> threads;
        for (unsigned i = 0; i < workers; ++i)
        {
            threads.emplace_back(
                [&]
                {
                    start.arrive_and_wait();
                    add_load_image_function(count_delivery);
                });
        }
        start.arrive_and_wait();
        ASSERT_TRUE(register_image(*graph, blank));
    }
    EXPECT_EQ(early_calls.load(), workers);
    EXPECT_EQ(later_calls.load(), workers);
    EXPECT_EQ(overlapped.load(), 0U);
}
} // namespace
