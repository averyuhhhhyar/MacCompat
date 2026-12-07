// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"

#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <barrier>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <pthread.h>

namespace
{

using namespace logic_compat;
using Accessors = std::array<TlvAccess*, 2>;
using Addresses = std::array<TlvAddresses, 2>;
using Markers = std::array<int, 2>;

Accessors published{};

extern "C" void publish_accessors(TlvAccess* app, TlvAccess* library)
{
    published = {app, library};
}

void access(const Accessors& getters, Markers before, Markers after, Addresses& result)
{
    for (usize image = 0; image < getters.size(); ++image)
    {
        SCOPED_TRACE(image == 0 ? "executable" : "dylib");
        ASSERT_EQ(getters[image](before[image], after[image], &result[image]), 0);
        EXPECT_NE(result[image].initialized, nullptr);
        EXPECT_NE(result[image].zero_fill, nullptr);
        EXPECT_EQ(reinterpret_cast<uptr>(result[image].initialized) % tlv_alignment, 0U);
        EXPECT_EQ(reinterpret_cast<uptr>(result[image].zero_fill) % tlv_alignment, 0U);
    }
    EXPECT_NE(result[0].initialized, result[1].initialized);
    EXPECT_NE(result[0].zero_fill, result[1].zero_fill);
}

void expect_stable(const Addresses& first, const Addresses& repeat)
{
    for (usize image = 0; image < first.size(); ++image)
    {
        EXPECT_EQ(first[image].initialized, repeat[image].initialized);
        EXPECT_EQ(first[image].zero_fill, repeat[image].zero_fill);
    }
}

void expect_separate(const Addresses& left, const Addresses& right)
{
    for (const auto& a : left)
    {
        for (const auto& b : right)
        {
            EXPECT_NE(a.initialized, b.initialized);
            EXPECT_NE(a.zero_fill, b.zero_fill);
        }
    }
}

void exercise_threads(const Accessors& getters, const Addresses& main)
{
    std::array<Addresses, 2> slots{};
    constexpr std::array<Markers, 2> markers{{{81, 94}, {107, 120}}};
    std::barrier phase(2);
    const auto worker = [&](usize index)
    {
        SCOPED_TRACE(::testing::Message() << "worker " << index);
        phase.arrive_and_wait();
        access(getters, {}, {}, slots[index]);
        phase.arrive_and_wait();

        // Even a broken implementation that aliases blocks must not race the test's writes.
        if (index == 0)
        {
            expect_separate(slots[0], slots[1]);
            expect_separate(slots[0], main);
            expect_separate(slots[1], main);
        }
        Addresses repeat{};
        for (usize turn = 0; turn < slots.size(); ++turn)
        {
            if (index == turn)
            {
                access(getters, {}, markers[index], repeat);
                expect_stable(slots[index], repeat);
            }
            phase.arrive_and_wait();
        }
        access(getters, markers[index], markers[index], repeat);
        expect_stable(slots[index], repeat);
    };
    std::jthread first(worker, 0);
    std::jthread second(worker, 1);
}

TEST(IntelTlvKeyExhaustion, BindReportsFailureAndRetriesAfterKeysAreReleased)
{
    const auto* root = std::getenv("MACCOMPAT_INTEL_TLV_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto directory = std::filesystem::path(root) / "classic";
    const auto executable = directory / "standalone";
    const auto hosts = runtime::host_images();

    // Initialize the loader's source fingerprinting before it has to compete for pthread keys.
    const auto warmup = macho::bind_graph(std::filesystem::path(root) / "no-tlv", root);
    ASSERT_TRUE(warmup) << warmup.error().message;
    const auto bind = [&]
    {
        return macho::bind_graph(executable, directory,
                                 macho::AbsoluteInstallNames::under_provider_root, hosts);
    };

    std::vector<pthread_key_t> keys;
    pthread_key_t key;
    int error;
    while ((error = ::pthread_key_create(&key, nullptr)) == 0)
    {
        keys.push_back(key);
    }
    const auto rejected = bind();
    for (const auto owned_key : keys)
    {
        EXPECT_EQ(::pthread_key_delete(owned_key), 0);
    }
    ASSERT_EQ(error, EAGAIN);
    ASSERT_FALSE(rejected);
    EXPECT_NE(rejected.error().message.find("pthread_key_create"), std::string::npos)
        << rejected.error().message;

    const auto bound = bind();
    ASSERT_TRUE(bound) << bound.error().message;
    char name[] = "standalone";
    char* arguments[] = {name, nullptr};
    const auto result = runtime::run_main(*bound, 1, arguments);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(*result, guest_success);
}

class IntelTlv : public ::testing::TestWithParam<const char*>
{
};

TEST_P(IntelTlv, KeepsPerImageAndPerThreadStateUntilGraphDestruction)
{
    const auto* root = std::getenv("MACCOMPAT_INTEL_TLV_FIXTURES");
    ASSERT_NE(root, nullptr);
    const auto directory = std::filesystem::path(root) / GetParam();
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    const std::array symbols{macho::host_function("_publish_accessors", publish_accessors)};
    hosts.push_back({"/usr/lib/libTlvTest.dylib", symbols});

    for (int binding = 0; binding < 2; ++binding)
    {
        SCOPED_TRACE(::testing::Message() << "binding " << binding);
        published = {};
        const auto bound =
            macho::bind_graph(directory / "threaded", directory,
                              macho::AbsoluteInstallNames::under_provider_root, hosts);
        ASSERT_TRUE(bound) << bound.error().message;
        char name[] = "threaded";
        char* arguments[] = {name, nullptr};
        const auto result = runtime::run_main(*bound, 1, arguments);
        ASSERT_TRUE(result) << result.error().message;
        ASSERT_EQ(*result, guest_success);
        ASSERT_NE(published[0], nullptr);
        ASSERT_NE(published[1], nullptr);
        constexpr Markers main_markers{app_main_marker, library_main_marker};
        Addresses main{}, repeat{};
        access(published, main_markers, main_markers, main);
        exercise_threads(published, main);
        access(published, main_markers, main_markers, repeat);
        expect_stable(main, repeat);
        published = {};
    }
}

INSTANTIATE_TEST_SUITE_P(Fixups, IntelTlv, ::testing::Values("classic", "chained"));

} // namespace
