// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>

#include <gtest/gtest.h>
#include <sys/mman.h>

namespace
{
constexpr usize page = 4096;
void* leftover = nullptr;
void* borrowed = nullptr;
void* host_page = MAP_FAILED;
int placement_errno = 0;
thread_local void* next_page = nullptr;

void place_next_page(void* address)
{
    next_page = address;
}

extern "C" void* __real_mmap(void*, size_t, int, int, int, off_t);
extern "C" void* __wrap_mmap(void* address, size_t length, int prot, int flags, int fd,
                             off_t offset)
{
    // Make the guest's next anonymous allocation land between two live owned fragments.
    if (next_page && !address && length == page && flags == (MAP_PRIVATE | MAP_ANONYMOUS))
    {
        address = next_page;
        next_page = nullptr;
        flags |= MAP_FIXED_NOREPLACE;
    }
    return __real_mmap(address, length, prot, flags, fd, offset);
}

void* observe_teardown(void* allocation, void* section)
{
    leftover = allocation;
    borrowed = section;
    auto* hint = static_cast<char*>(allocation) + page;
    host_page = ::mmap(hint, page, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    placement_errno = host_page == MAP_FAILED ? errno : 0;
    if (host_page != MAP_FAILED)
    {
        *static_cast<char*>(host_page) = 31;
    }
    return host_page;
}

int observe_pages(void* region, const int* expected, int count)
{
    const auto start = reinterpret_cast<uptr>(region);
    std::unique_ptr<FILE, int (*)(FILE*)> maps(std::fopen("/proc/self/maps", "r"), std::fclose);
    if (!maps || count <= 0 || count > 16)
    {
        return 0;
    }
    std::array<int, 16> observed;
    observed.fill(-1);
    char line[4096];
    while (std::fgets(line, sizeof(line), maps.get()))
    {
        unsigned long low, high;
        char rights[5];
        if (std::sscanf(line, "%lx-%lx %4s", &low, &high, rights) != 3 ||
            low >= start + count * page || high <= start)
        {
            continue;
        }
        for (int i = 0; i < count; ++i)
        {
            const auto address = start + i * page;
            if (address >= low && address < high)
            {
                if (rights[2] != '-' || rights[3] != 'p')
                {
                    return 0;
                }
                observed[i] = (rights[0] == 'r') + 2 * (rights[1] == 'w');
            }
        }
    }
    return !std::ferror(maps.get()) && std::equal(expected, expected + count, observed.begin());
}

TEST(DarwinVm, ModelAndLaunchTeardown)
{
    using namespace logic_compat;
    const auto* path = std::getenv("MACCOMPAT_VM_GUEST");
    ASSERT_NE(path, nullptr);
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    const std::array hooks{macho::host_function("_observe_pages", &observe_pages),
                           macho::host_function("_place_next_page", &place_next_page),
                           macho::host_function("_observe_teardown", &observe_teardown)};
    hosts.push_back({"/usr/lib/libVmFixture.dylib", hooks});
    const auto graph = macho::bind_graph(path, std::filesystem::path(path).parent_path(),
                                         macho::AbsoluteInstallNames::under_provider_root, hosts);
    ASSERT_TRUE(graph) << graph.error().message;
    const auto fd_count = []
    {
        return std::distance(std::filesystem::directory_iterator("/proc/self/fd"), {});
    };
    for (int run = 0; run < 2; ++run)
    {
        char name[] = "darwin-vm";
        char early[] = "early";
        char* arguments[] = {name, run ? early : nullptr, nullptr};
        leftover = borrowed = nullptr;
        const auto before = fd_count();
        const auto result = runtime::run_main(*graph, run ? 2 : 1, arguments);
        std::array<int, 16> writable;
        writable.fill(3);
        EXPECT_NE(host_page, MAP_FAILED) << "middle page placement errno: " << placement_errno;
        if (host_page != MAP_FAILED)
        {
            EXPECT_EQ(host_page, static_cast<char*>(leftover) + page);
            EXPECT_TRUE(observe_pages(host_page, writable.data(), 1));
            EXPECT_EQ(::munmap(host_page, page), 0);
            host_page = MAP_FAILED;
        }
        ASSERT_TRUE(result) << result.error().message;
        ASSERT_EQ(*result, run ? 19 : 0) << "guest line " << *result;
        ASSERT_NE(leftover, nullptr);
        const int unmapped[3] = {-1, -1, -1};
        ASSERT_TRUE(observe_pages(leftover, unmapped, 3));
        ASSERT_TRUE(observe_pages(borrowed, writable.data(), writable.size()));
        if (run != 0)
        {
            EXPECT_EQ(fd_count(), before); // Exclude GNUstep's first-use initialization.
            std::printf("after guest teardown: live owned pages = 0, fd delta = %td\n",
                        fd_count() - before);
        }
    }
}
} // namespace
