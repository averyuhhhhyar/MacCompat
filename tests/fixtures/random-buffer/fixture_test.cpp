// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <vector>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat;

constexpr std::array<std::size_t, 4> lengths{8, 8, 0, 257};
std::size_t calls = 0;

u32 record_word()
{
    return 0xfedcba98U;
}

void record_fill(void* buffer, std::size_t length)
{
    ASSERT_LT(calls, lengths.size());
    ASSERT_EQ(length, lengths[calls]);
    ASSERT_NE(buffer, nullptr);
    ++calls;
    std::memset(buffer, static_cast<int>(calls), length);
}

TEST(RandomBuffer, NativeExportAndGuestWriteExtents)
{
    const auto hosts = runtime::host_images();
    const auto system =
        std::ranges::find(hosts, "/usr/lib/libSystem.B.dylib", &macho::HostImage::install_name);
    ASSERT_NE(system, hosts.end());
    std::vector symbols(system->symbols.begin(), system->symbols.end());
    const auto entry = std::ranges::find(symbols, "_arc4random_buf", &macho::HostSymbol::name);
    ASSERT_NE(entry, symbols.end());
    static_assert(sizeof(std::size_t) == 8);
    void (*const native)(void*, std::size_t) = &::arc4random_buf;
    ASSERT_EQ(entry->address, reinterpret_cast<uptr>(native));

    *entry = macho::host_function(entry->name, record_fill);
    const auto word = std::ranges::find(symbols, "_arc4random", &macho::HostSymbol::name);
    ASSERT_NE(word, symbols.end());
    ASSERT_EQ(word->address, macho::host_function(word->name, &::arc4random).address);
    *word = macho::host_function(word->name, record_word);
    const std::array providers{macho::HostImage{system->install_name, symbols}};
    const char* const path = std::getenv("MACCOMPAT_RANDOM_BUFFER_GUEST");
    ASSERT_NE(path, nullptr);
    const std::filesystem::path guest(path);
    const auto bound = macho::bind_graph(
        guest, guest.parent_path(), macho::AbsoluteInstallNames::under_provider_root, providers);
    ASSERT_TRUE(bound) << bound.error().message;
    char name[] = "RandomBuffer";
    char mode[] = "record";
    char* argv[] = {name, mode, nullptr};
    calls = 0;
    const auto result = runtime::run_main(*bound, 2, argv);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(*result, 0);
    EXPECT_EQ(calls, lengths.size());
}
} // namespace
