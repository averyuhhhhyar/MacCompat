// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <cstdlib>
#include <cstring>

#include <gtest/gtest.h>
#include <sys/mman.h>
#include <unistd.h>

namespace
{
using namespace logic_compat;

TEST(ImageQueries, OnlyTheRunningGraphAnswers)
{
    const char* path = std::getenv("MACCOMPAT_IMAGE_QUERY_GUEST");
    ASSERT_NE(path, nullptr);
    const std::filesystem::path entry(path);
    const auto bind = [&]
    {
        return macho::bind_graph(entry, entry.parent_path(),
                                 macho::AbsoluteInstallNames::under_provider_root,
                                 runtime::host_images());
    };
    const auto first = bind();
    ASSERT_TRUE(first) << first.error().message;
    const auto second = bind();
    ASSERT_TRUE(second) << second.error().message;
    const auto dladdr = first->find_export("_dladdr");
    const auto getsectiondata = first->find_export("_getsectiondata");
    ASSERT_TRUE(dladdr && *dladdr && getsectiondata && *getsectiondata);
    using Address = int (*)(const void*, macho::ImageAddressInfo*) noexcept;
    using Section = std::byte* (*)(const void*, const char*, const char*, u64*) noexcept;
    std::string executable(path), library((entry.parent_path() / "markers.dylib").string());
    std::array<char*, 4> args{executable.data(), executable.data(), library.data(), nullptr};
    const long page = ::sysconf(_SC_PAGESIZE);
    ASSERT_GT(page, 0);
    void* pages =
        ::mmap(nullptr, 3 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    ASSERT_NE(pages, MAP_FAILED);
    const auto unmap = [page](void* p)
    {
        ::munmap(p, 3 * page);
    };
    const std::unique_ptr<void, decltype(unmap)> memory(pages, unmap);
    auto* boundary = static_cast<unsigned char*>(pages) + page;
    std::array boundaries{boundary, boundary + page};
    std::memset(boundaries[1] - 8, 0xa5, 32);
    ASSERT_EQ(::mprotect(boundaries[1], page, PROT_READ), 0);
    for (const auto* graph : {&*first, &*second, &*first})
    {
        const auto* foreign = (graph == &*first ? second : first)->image_header(0);
        ASSERT_NE(foreign, graph->image_header(0));
        const auto slot = graph->writable_export(0, "_foreign_header", sizeof(foreign));
        ASSERT_TRUE(slot) << slot.error().message;
        std::memcpy(*slot, &foreign, sizeof(foreign));
        const auto out = graph->writable_export(0, "_page_boundaries", sizeof(boundaries));
        ASSERT_TRUE(out) << out.error().message;
        std::memcpy(*out, boundaries.data(), sizeof(boundaries));
        const auto result = runtime::run_main(*graph, 3, args.data());
        ASSERT_TRUE(result) << result.error().message;
        EXPECT_EQ(*result, 0);
        macho::ImageAddressInfo info{};
        u64 size = 17;
        EXPECT_EQ(reinterpret_cast<Address>(*dladdr)(graph->image_header(0), &info), 0);
        EXPECT_EQ(reinterpret_cast<Section>(*getsectiondata)(graph->image_header(0), "__DATA",
                                                             "__app_marker", &size),
                  nullptr);
        EXPECT_EQ(size, 17U);
    }
}
} // namespace
