// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <memory>

#include <gtest/gtest.h>
#include <sys/mman.h>
#include <unistd.h>

namespace
{
using namespace logic_compat;

TEST(StringOperations, DirectBindingsAndBoundedReadAtPageEnd)
{
    const char* path = std::getenv("MACCOMPAT_STRING_GUEST");
    ASSERT_NE(path, nullptr);
    const std::filesystem::path entry(path);
    const auto graph =
        macho::bind_graph(entry, entry.parent_path(),
                          macho::AbsoluteInstallNames::under_provider_root, runtime::host_images());
    ASSERT_TRUE(graph) << graph.error().message;
    const std::array expected{macho::host_function("_strcat", &std::strcat),
                              macho::host_function("_strncat", &std::strncat),
                              macho::host_function("_strnlen", &::strnlen),
                              macho::host_function("_wcslen", &std::wcslen)};
    for (const auto& function : expected)
    {
        const auto address = graph->find_export(function.name);
        ASSERT_TRUE(address) << address.error().message;
        EXPECT_EQ(*address, function.address) << function.name;
    }

    const long page = ::sysconf(_SC_PAGESIZE);
    ASSERT_GE(page, 3);
    void* pages =
        ::mmap(nullptr, 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ASSERT_NE(pages, MAP_FAILED);
    const auto unmap = [page](void* p)
    {
        ::munmap(p, 2 * page);
    };
    const std::unique_ptr<void, decltype(unmap)> memory(pages, unmap);
    char* const boundary = static_cast<char*>(pages) + page;
    ASSERT_EQ(::mprotect(boundary, page, PROT_NONE), 0);
    char* const input = boundary - 3;
    std::memcpy(input, "xyz", 3);
    const auto slot = graph->writable_export(0, "_bounded_input", sizeof(input));
    ASSERT_TRUE(slot) << slot.error().message;
    std::memcpy(*slot, &input, sizeof(input));
    char name[] = "StringOperations";
    char* args[] = {name, nullptr};
    const auto result = runtime::run_main(*graph, 1, args);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(*result, 0);
}
} // namespace
