// SPDX-License-Identifier: GPL-3.0-or-later
#include "../intel_tlv_storage.hpp"

#include <array>
#include <barrier>
#include <optional>
#include <thread>

#include <gtest/gtest.h>

namespace
{

TEST(IntelTlvStorageTest, LiveThreadGetsNewTemplateAfterDescriptorKeyIsReused)
{
    // The initial byte is not itself aligned; a later variable is aligned to 64.
    alignas(64) std::array<std::byte, 65> source{};
    const auto bytes = std::span(source).subspan(1);
    std::optional<logic_compat::macho::detail::IntelTlvStorage> image;
    std::barrier step(2);
    std::jthread worker(
        [&]
        {
            for (const auto expected : {std::byte{41}, std::byte{73}})
            {
                step.arrive_and_wait();
                auto* base = static_cast<std::byte*>(image->address(0));
                EXPECT_EQ(reinterpret_cast<uptr>(base) % 64, 1u);
                EXPECT_EQ(image->address(63), base + 63);
                EXPECT_EQ(*base, expected);
                *base = std::byte{99};
                step.arrive_and_wait();
            }
        });
    for (const auto initial : {std::byte{41}, std::byte{73}})
    {
        bytes.front() = initial;
        image.emplace(bytes, 64);
        bytes.front() = std::byte{0}; // Each image owns its post-fixup snapshot.
        step.arrive_and_wait();
        step.arrive_and_wait();
        image.reset();
    }
}

TEST(IntelTlvStorageTest, EarlierThreadLocalDestructorSeesSameAddressAndMutatedValue)
{
    struct ExitCheck
    {
        logic_compat::macho::detail::IntelTlvStorage& image;
        bool& same_address;
        std::byte& exit_value;
        std::byte* original{};

        ~ExitCheck()
        {
            const auto* current = static_cast<const std::byte*>(image.address(0));
            same_address = current != nullptr && current == original;
            if (same_address)
            {
                exit_value = *current;
            }
        }
    };

    const std::array source{std::byte{41}};
    logic_compat::macho::detail::IntelTlvStorage image(source, 1);
    bool same_address = false;
    std::byte exit_value{};
    std::jthread worker(
        [&]
        {
            thread_local ExitCheck cleanup{image, same_address, exit_value};
            cleanup.original = static_cast<std::byte*>(image.address(0));
            ASSERT_NE(cleanup.original, nullptr);
            *cleanup.original = std::byte{99};
        });
    worker.join();

    EXPECT_TRUE(same_address);
    EXPECT_EQ(exit_value, std::byte{99});
}

} // namespace
