// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/os_log/exports.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <span>
#include <sstream>
#include <thread>

#include <gtest/gtest.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>
#include <sys/wait.h>
#include <unistd.h>

namespace
{

TEST(OSLogExports, DefaultDataSymbolIsTheImmortalObject)
{
    using logic_compat::macho::HostSymbol;
    const auto symbols = logic_compat::os_log::exports();
    const auto symbol = std::ranges::find(symbols, "__os_log_default", &HostSymbol::name);
    ASSERT_NE(symbol, symbols.end());
    const auto object = reinterpret_cast<id>(symbol->address);
    ASSERT_NE(object, nullptr);
    const auto cls = object_getClass(object);
    ASSERT_NE(cls, nullptr);
    EXPECT_FALSE(class_isMetaClass(cls));
    EXPECT_EQ(objc_retain(object), object);
    EXPECT_EQ(logic_compat::objc::gnu::message<unsigned long>(object, "retainCount"), ~0UL);
    objc_release(object);
    EXPECT_EQ(logic_compat::objc::gnu::message<unsigned long>(object, "retainCount"), ~0UL);
}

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

using Emit = void (*)(const void*, id, std::uint8_t, std::uint64_t, const char*, const char*,
                      const std::uint8_t*, std::uint32_t) noexcept;

void run_exit_signpost()
{
    using logic_compat::macho::HostSymbol;
    const auto symbols = logic_compat::os_log::exports();
    const auto create = std::ranges::find(symbols, "_os_log_create", &HostSymbol::name);
    const auto emit =
        std::ranges::find(symbols, "__os_signpost_emit_with_name_impl", &HostSymbol::name);
    if (create == symbols.end() || emit == symbols.end())
    {
        std::_Exit(1);
    }
    using Create = id (*)(const char*, const char*) noexcept;
    static const auto handle = reinterpret_cast<Create>(create->address)("test", "late");
    static const auto record = reinterpret_cast<Emit>(emit->address);
    logic_compat::initialize_logging();
    logic_compat::set_log_level(logic_compat::LogLevel::trace);
    if (std::atexit(
            []
            {
                record(nullptr, handle, 2, 42, "late_interval", "finished", nullptr, 0);
                objc_release(handle);
            }) != 0)
    {
        std::_Exit(1);
    }
    record(nullptr, handle, 1, 42, "late_interval", "start", nullptr, 0);
    std::exit(0);
}

TEST(OSLogExports, ExitHandlerRegisteredBeforeFirstSignpostCanFinishItsInterval)
{
    EXPECT_EXIT(run_exit_signpost(), ::testing::ExitedWithCode(0),
                "os_signpost test/late end late_interval id=[0-9a-f]+ finished");
}

TEST(OSLogExports, ForkedProcessUsesItsOwnLabelForAnInheritedSignpost)
{
    using logic_compat::macho::HostSymbol;
    using Create = id (*)(const char*, const char*) noexcept;
    const auto symbols = logic_compat::os_log::exports();
    const auto create = std::ranges::find(symbols, "_os_log_create", &HostSymbol::name);
    const auto emit =
        std::ranges::find(symbols, "__os_signpost_emit_with_name_impl", &HostSymbol::name);
    ASSERT_NE(create, symbols.end());
    ASSERT_NE(emit, symbols.end());
    const auto handle = reinterpret_cast<Create>(create->address)("test", "fork");
    ASSERT_NE(handle, nullptr);

    const auto event = [&]
    {
        std::ostringstream output;
        const auto previous = spdlog::default_logger();
        auto logger = std::make_shared<spdlog::logger>(
            previous->name(), std::make_shared<spdlog::sinks::ostream_sink_mt>(output));
        logger->set_pattern("%v");
        logger->set_level(spdlog::level::trace);
        spdlog::set_default_logger(logger);
        reinterpret_cast<Emit>(emit->address)(nullptr, handle, 0, 42, "section_scan", "payload",
                                              nullptr, 0);
        spdlog::set_default_logger(previous);
        return output.str();
    };

    const auto parent = event();
    EXPECT_TRUE(parent.starts_with("os_signpost test/fork event section_scan id="));
    const auto child = fork();
    if (child == 0)
    {
        const auto own = event();
        _exit(own.size() == parent.size() && own != parent && own == event() ? 0 : 1);
    }
    EXPECT_EQ(event(), parent);
    objc_release(handle);
    ASSERT_GT(child, 0);
    int status;
    pid_t waited;
    do
    {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    ASSERT_EQ(waited, child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 0);
}

} // namespace
