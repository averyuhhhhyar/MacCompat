// SPDX-License-Identifier: GPL-3.0-or-later
#include "../macho_lazy_traps_internal.hpp"

#include <atomic>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

// Enters target the way a stub would, but from a stack that is off by eight.
extern "C" void maccompat_test_jump_with_misaligned_stack(std::uintptr_t target);
asm(R"(
    .pushsection .text
    .globl maccompat_test_jump_with_misaligned_stack
    .type maccompat_test_jump_with_misaligned_stack, @function
maccompat_test_jump_with_misaligned_stack:
    sub $8, %rsp
    jmp *%rdi
    .size maccompat_test_jump_with_misaligned_stack, . - maccompat_test_jump_with_misaligned_stack
    .popsection
)");

namespace
{

using logic_compat::macho::ErrorCode;
using logic_compat::macho::MissingLazyImport;
using logic_compat::macho::detail::MissingLazyTraps;

constexpr std::uint64_t unlimited = std::numeric_limits<std::uint64_t>::max();

// Returns, which a real handler must not: the entry still may not return.
void report(const MissingLazyImport& import) noexcept
{
    const bool aligned = reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0)) % 16 == 0;
    std::fprintf(stderr, "missing %s for %s in %s on %s stack\n", import.symbol.c_str(),
                 import.importer.c_str(), import.provider.c_str(),
                 aligned ? "an aligned" : "a misaligned");
}

MissingLazyImport import(std::size_t index)
{
    return {"_missing" + std::to_string(index), "/app/importer", "/usr/lib/libprovider.dylib"};
}

void call(std::uintptr_t entry)
{
    reinterpret_cast<void (*)()>(entry)();
}

TEST(MachOLazyTraps, EmptyPoolSealsAndContainsNothing)
{
    MissingLazyTraps traps(&report);
    const auto sealed = traps.seal();
    EXPECT_TRUE(sealed);
    EXPECT_TRUE(traps.imports().empty());
    EXPECT_FALSE(traps.contains(0));
}

TEST(MachOLazyTraps, ChargesEachRecordAndRefusesOneBeyondTheBudget)
{
    MissingLazyTraps traps(&report);
    const auto record = import(0);
    const std::uint64_t cost =
        sizeof(record) + record.symbol.size() + record.importer.size() + record.provider.size() + 3;
    auto budget = 2 * cost - 1;
    const auto first = traps.add(record, budget);
    ASSERT_TRUE(first) << first.error().message;
    EXPECT_EQ(budget, cost - 1);
    const auto second = traps.add(record, budget);
    ASSERT_FALSE(second);
    EXPECT_EQ(second.error().code, ErrorCode::dependency_limit);
    EXPECT_NE(second.error().message.find("metadata limit"), std::string::npos);
    EXPECT_EQ(budget, cost - 1);
    EXPECT_EQ(traps.imports().size(), 1);
}

TEST(MachOLazyTraps, EveryEntryUpToTheCapReportsItsOwnImportAndTheNextIsRefused)
{
    MissingLazyTraps traps(&report);
    auto budget = unlimited;
    std::vector<std::uintptr_t> entries;
    for (std::size_t index = 0; index < MissingLazyTraps::max_entries; ++index)
    {
        const auto entry = traps.add(import(index), budget);
        ASSERT_TRUE(entry) << index << ": " << entry.error().message;
        entries.push_back(*entry);
    }
    const auto beyond = traps.add(import(MissingLazyTraps::max_entries), budget);
    ASSERT_FALSE(beyond);
    EXPECT_EQ(beyond.error().code, ErrorCode::dependency_limit);
    EXPECT_NE(beyond.error().message.find("entry limit"), std::string::npos);
    EXPECT_EQ(traps.imports().size(), MissingLazyTraps::max_entries);

    for (std::size_t index = 1; index < entries.size(); ++index)
    {
        ASSERT_EQ(entries[index] - entries[index - 1], 16) << index;
    }
    EXPECT_FALSE(traps.contains(entries.front() - 1));
    EXPECT_TRUE(traps.contains(entries.front()));
    EXPECT_TRUE(traps.contains(entries.back() + 15));
    EXPECT_FALSE(traps.contains(entries.back() + 16));

    const auto sealed = traps.seal();
    ASSERT_TRUE(sealed) << sealed.error().message;
    const auto aborted = ::testing::KilledBySignal(SIGABRT);
    EXPECT_EXIT(call(entries.front()), aborted,
                "^missing _missing0 for /app/importer in /usr/lib/libprovider.dylib on an "
                "aligned stack\n$");
    EXPECT_EXIT(call(entries[257]), aborted, "^missing _missing257 for .* on an aligned stack\n$");
    EXPECT_EXIT(call(entries.back()), aborted,
                "^missing _missing16383 for .* on an aligned stack\n$");
    EXPECT_EXIT(maccompat_test_jump_with_misaligned_stack(entries[1]), aborted,
                "^missing _missing1 for .* on an aligned stack\n$");
}

TEST(MachOLazyTraps, ConcurrentCallersEachReachTheHandlerBeforeTheProcessAborts)
{
    static std::atomic<int> reported;
    MissingLazyTraps traps(
        [](const MissingLazyImport& import) noexcept
        {
            // Hold every caller in its handler until all four are inside.
            ++reported;
            while (reported != 4)
            {
                std::this_thread::yield();
            }
            std::fprintf(stderr, "%s\n", import.symbol.c_str());
        });
    auto budget = unlimited;
    std::vector<std::uintptr_t> entries;
    for (std::size_t index = 0; index < 4; ++index)
    {
        entries.push_back(traps.add(import(index), budget).value());
    }
    ASSERT_TRUE(traps.seal());
    const auto race = [&]
    {
        std::vector<std::thread> callers;
        for (const auto entry : entries)
        {
            callers.emplace_back(call, entry);
        }
        for (auto& caller : callers)
        {
            caller.join();
        }
    };
    EXPECT_EXIT(race(), ::testing::KilledBySignal(SIGABRT), "_missing[0-3]\n");
}

} // namespace
