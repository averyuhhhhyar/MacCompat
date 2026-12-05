// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/macho/mapping.hpp>

#include <algorithm>
#include <cerrno>
#include <fstream>
#include <sstream>
#include <string_view>
#include <utility>

#include <gtest/gtest.h>
#include <sys/mman.h>
#include <unistd.h>

namespace
{

using logic_compat::macho::ErrorCode;
using logic_compat::macho::map_image;

constexpr std::uint64_t image_base = 0x1'0000'0000;
constexpr std::size_t page = 4096;
constexpr std::size_t segment_size = 72;
constexpr std::size_t pagezero = 32;
constexpr std::size_t text = pagezero + segment_size;
constexpr std::size_t data = text + segment_size;
constexpr std::size_t text_file_offset = 513;
constexpr std::size_t data_file_offset = 521;

thread_local int calls_before_failure = -1;
thread_local void* failed_address = nullptr;

void put_le(std::vector<std::byte>& bytes, std::size_t offset, std::uint64_t value,
            std::size_t width = 4)
{
    for (std::size_t index = 0; index < width; ++index)
    {
        bytes[offset + index] = static_cast<std::byte>(value >> (8 * index));
    }
}

std::vector<std::byte> image_bytes()
{
    std::vector<std::byte> bytes(1024);
    put_le(bytes, 0, 0xfeedfacf);
    put_le(bytes, 4, 0x01000007);
    put_le(bytes, 8, 3);
    put_le(bytes, 12, 2);
    put_le(bytes, 16, 3);
    put_le(bytes, 20, 3 * segment_size);
    const auto segment = [&](std::size_t offset, std::string_view name, std::uint64_t address,
                             std::uint64_t size, std::uint64_t file_offset, std::uint64_t file_size,
                             unsigned protection)
    {
        put_le(bytes, offset, 0x19);
        put_le(bytes, offset + 4, segment_size);
        for (std::size_t index = 0; index < name.size(); ++index)
        {
            bytes[offset + 8 + index] = static_cast<std::byte>(name[index]);
        }
        put_le(bytes, offset + 24, address, 8);
        put_le(bytes, offset + 32, size, 8);
        put_le(bytes, offset + 40, file_offset, 8);
        put_le(bytes, offset + 48, file_size, 8);
        put_le(bytes, offset + 56, protection);
        put_le(bytes, offset + 60, protection);
    };
    segment(pagezero, "__PAGEZERO", 0, image_base, 0, 0, 0);
    segment(text, "__TEXT", image_base, 16, text_file_offset, 3, 5);
    segment(data, "__DATA", image_base + 3 * page, page + 1, data_file_offset, 1, 3);
    bytes[text_file_offset] = std::byte{0x11};
    bytes[text_file_offset + 2] = std::byte{0x33};
    bytes[text_file_offset + 3] = std::byte{0xff};
    bytes[data_file_offset] = std::byte{0x44};
    bytes[data_file_offset + 1] = std::byte{0xff};
    return bytes;
}

std::vector<std::byte> universal_image()
{
    const auto thin = image_bytes();
    std::vector<std::byte> bytes(page + thin.size());
    const auto put_be = [&](std::size_t offset, std::uint32_t value)
    {
        for (std::size_t index = 0; index < 4; ++index)
        {
            bytes[offset + index] = static_cast<std::byte>(value >> (8 * (3 - index)));
        }
    };
    put_be(0, 0xcafebabe);
    put_be(4, 1);
    put_be(8, 0x01000007);
    put_be(12, 3);
    put_be(16, page);
    put_be(20, thin.size());
    put_be(24, 12);
    std::ranges::copy(thin, bytes.begin() + page);
    return bytes;
}

std::string permissions_at(std::uintptr_t target)
{
    std::ifstream maps("/proc/self/maps");
    for (std::string line; std::getline(maps, line);)
    {
        std::istringstream fields(line);
        std::uintptr_t first = 0;
        std::uintptr_t last = 0;
        char separator{};
        std::string permissions;
        if (fields >> std::hex >> first >> separator >> last >> permissions && separator == '-' &&
            first <= target && target < last)
        {
            return permissions;
        }
    }
    return {};
}

} // namespace

extern "C" int __real_mprotect(void* address, std::size_t size, int protection);

extern "C" int __wrap_mprotect(void* address, std::size_t size, int protection)
{
    if (calls_before_failure == 0)
    {
        calls_before_failure = -1;
        failed_address = address;
        errno = EACCES;
        return -1;
    }
    if (calls_before_failure > 0)
    {
        --calls_before_failure;
    }
    return __real_mprotect(address, size, protection);
}

TEST(MachOMapping, CopiesSliceRelativeBytesAndAppliesProtections)
{
    ASSERT_EQ(sysconf(_SC_PAGESIZE), page);
    auto result = map_image(universal_image());
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(result->guest_base(), image_base);
    EXPECT_EQ(result->size(), 5 * page);
    auto* const base = result->host_base();
    const auto address = reinterpret_cast<std::uintptr_t>(base);
    EXPECT_EQ(permissions_at(address), "r-xp");
    EXPECT_EQ(permissions_at(address + page), "---p");
    EXPECT_EQ(permissions_at(address + 3 * page), "rw-p");
    EXPECT_EQ(base[0], std::byte{0x11});
    EXPECT_EQ(base[2], std::byte{0x33});
    EXPECT_TRUE(std::all_of(base + 3, base + page,
                            [](std::byte byte)
                            {
                                return byte == std::byte{0};
                            }));
    EXPECT_EQ(base[3 * page], std::byte{0x44});
    EXPECT_TRUE(std::all_of(base + 3 * page + 1, base + 5 * page,
                            [](std::byte byte)
                            {
                                return byte == std::byte{0};
                            }));
    base[3 * page + 1] = std::byte{0x77};
    EXPECT_EQ(base[3 * page + 1], std::byte{0x77});
}

TEST(MachOMapping, MovesOwnershipAndReleasesBothReservations)
{
    std::uintptr_t first = 0;
    std::uintptr_t second = 0;
    {
        auto left = map_image(image_bytes());
        auto right = map_image(image_bytes());
        ASSERT_TRUE(left);
        ASSERT_TRUE(right);
        first = reinterpret_cast<std::uintptr_t>(left->host_base());
        second = reinterpret_cast<std::uintptr_t>(right->host_base());
        {
            auto owner = std::move(*right);
            *left = std::move(owner);
        }
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(left->host_base()), second);
        EXPECT_EQ(permissions_at(second), "r-xp");
        EXPECT_TRUE(permissions_at(first).empty());
    }
    EXPECT_TRUE(permissions_at(second).empty());
}

TEST(MachOMapping, RollsBackAfterSecondSegmentProtectionFailure)
{
    const auto bytes = image_bytes();
    calls_before_failure = 3;
    const auto result = map_image(bytes);
    calls_before_failure = -1;
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code, ErrorCode::mapping_failed);
    EXPECT_EQ(result.error().offset, data_file_offset);
    ASSERT_NE(failed_address, nullptr);
    const auto address = reinterpret_cast<std::uintptr_t>(std::exchange(failed_address, nullptr));
    EXPECT_TRUE(permissions_at(address).empty());
    EXPECT_TRUE(permissions_at(address - 3 * page).empty());
}

TEST(MachOMapping, MapsAFileEmptySegmentAndPropagatesInvalidFileExtents)
{
    auto bytes = image_bytes();
    put_le(bytes, data + 48, 0, 8);
    const auto result = map_image(bytes);
    ASSERT_TRUE(result) << result.error().message;
    const auto* const zero_fill = result->host_base() + 3 * page;
    EXPECT_TRUE(std::all_of(zero_fill, zero_fill + 2 * page,
                            [](std::byte byte)
                            {
                                return byte == std::byte{0};
                            }));

    put_le(bytes, data + 40, bytes.size(), 8);
    put_le(bytes, data + 48, 1, 8);
    const auto invalid = map_image(bytes);
    ASSERT_FALSE(invalid);
    EXPECT_EQ(invalid.error().code, ErrorCode::malformed);
    EXPECT_EQ(invalid.error().offset, data + 40);
}

TEST(MachOMapping, RejectsUnsupportedLayouts)
{
    const auto rejects = [](std::size_t offset, std::uint64_t value, std::size_t width)
    {
        auto bytes = image_bytes();
        put_le(bytes, offset, value, width);
        const auto result = map_image(bytes);
        ASSERT_FALSE(result);
        EXPECT_EQ(result.error().code, ErrorCode::unsupported_mapping);
    };
    rejects(data + 24, image_base, 8);
    rejects(data + 24, image_base + 1, 8);
    rejects(data + 24, image_base + 512 * 1024 * 1024, 8);
    rejects(data + 24, 0xffff'ffff'ffff'f000, 8);
    rejects(text + 32, 2, 8);
    rejects(text + 56, 1, 4);
    rejects(data + 56, 8, 4);
    rejects(data + 68, 1, 4);
    rejects(pagezero + 32, image_base + page, 8);
    rejects(12, 1, 4);
}
