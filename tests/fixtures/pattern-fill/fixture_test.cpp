// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>

#include <gtest/gtest.h>
#include <sys/mman.h>
#include <unistd.h>

namespace
{
using namespace logic_compat;

TEST(PatternFill, IntelCallerAtPageBoundaries)
{
    const char* path = std::getenv("MACCOMPAT_PATTERN_GUEST");
    ASSERT_NE(path, nullptr);
    const std::filesystem::path guest(path);
    const auto graph =
        macho::bind_graph(guest, guest.parent_path(),
                          macho::AbsoluteInstallNames::under_provider_root, runtime::host_images());
    ASSERT_TRUE(graph) << graph.error().message;

    const long page = ::sysconf(_SC_PAGESIZE);
    ASSERT_GE(page, 1538);
    void* const pages =
        ::mmap(nullptr, 3 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ASSERT_NE(pages, MAP_FAILED);
    const auto unmap = [page](void* p)
    {
        ::munmap(p, 3 * page);
    };
    const std::unique_ptr<void, decltype(unmap)> memory(pages, unmap);
    auto* const dst_end = static_cast<unsigned char*>(pages) + page;
    auto* const pattern_end = dst_end + page;
    for (int i = 0; i < 17; ++i)
    {
        (pattern_end - 17)[i] = static_cast<unsigned char>(i * 15);
    }
    ASSERT_EQ(::mprotect(dst_end, page, PROT_READ), 0);
    ASSERT_EQ(::mprotect(pattern_end, page, PROT_NONE), 0);
    const std::array ends{dst_end, pattern_end};
    const auto slot = graph->writable_export(0, "_page_ends", sizeof(ends));
    ASSERT_TRUE(slot) << slot.error().message;
    std::memcpy(*slot, ends.data(), sizeof(ends));

    char name[] = "PatternFill";
    char* args[] = {name, nullptr};
    const auto result = runtime::run_main(*graph, 1, args);
    ASSERT_TRUE(result) << result.error().message;
    EXPECT_EQ(*result, 0);
}
} // namespace
