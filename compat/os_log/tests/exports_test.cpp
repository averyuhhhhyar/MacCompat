// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/os_log/exports.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <thread>

#include <gtest/gtest.h>

namespace
{

TEST(OSLogExports, RejectsMissingNamesAndReusesHandlesForTheSameName)
{
    using logic_compat::macho::HostSymbol;
    const auto symbols = logic_compat::os_log::exports();
    const auto symbol = std::ranges::find(symbols, "_os_log_create", &HostSymbol::name);
    ASSERT_NE(symbol, symbols.end());
    ASSERT_NE(symbol->address, 0U);
    using Create = id (*)(const char*, const char*) noexcept;
    const auto create = reinterpret_cast<Create>(symbol->address);
    EXPECT_EQ(create(nullptr, "test"), nullptr);
    EXPECT_EQ(create("test", nullptr), nullptr);
    const auto first = create("org.maccompat.tests", "os_log");
    const auto second = create("org.maccompat.tests", "os_log");
    EXPECT_NE(first, nullptr);
    EXPECT_EQ(first, second);
    objc_release(second);
    objc_release(first);
}

TEST(OSLogExports, ConcurrentGeneratorsReturnDistinctUsableIdentifiers)
{
    using logic_compat::macho::HostSymbol;
    const auto symbols = logic_compat::os_log::exports();
    const auto create = std::ranges::find(symbols, "_os_log_create", &HostSymbol::name);
    const auto generate = std::ranges::find(symbols, "_os_signpost_id_generate", &HostSymbol::name);
    ASSERT_NE(create, symbols.end());
    ASSERT_NE(generate, symbols.end());
    using Create = id (*)(const char*, const char*) noexcept;
    using Generate = std::uint64_t (*)(id) noexcept;
    const auto log = reinterpret_cast<Create>(create->address)("test", "concurrent");
    ASSERT_NE(log, nullptr);
    const auto next_id = reinterpret_cast<Generate>(generate->address);
    std::array<std::uint64_t, 2048> ids{};
    {
        std::array<std::jthread, 4> workers;
        std::span<std::uint64_t> batches{ids};
        for (auto& worker : workers)
        {
            constexpr auto count = ids.size() / workers.size();
            worker = std::jthread(
                [=, batch = batches.first(count)]
                {
                    std::ranges::generate(batch,
                                          [=]
                                          {
                                              return next_id(log);
                                          });
                });
            batches = batches.subspan(count);
        }
    }
    objc_release(log);
    std::ranges::sort(ids);
    EXPECT_NE(ids.front(), 0U);
    EXPECT_NE(ids.back(), UINT64_MAX);
    EXPECT_EQ(std::ranges::find(ids, UINT64_C(0xeeeeb0b5b2b2eeee)), ids.end());
    EXPECT_EQ(std::ranges::adjacent_find(ids), ids.end());
}

} // namespace
