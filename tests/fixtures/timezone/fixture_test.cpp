// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include "../../../compat/runtime/process_vars.hpp"
#include "../../../compat/runtime/timezone_rules.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <thread>

#include <gtest/gtest.h>
#include <unistd.h>

namespace
{
using namespace logic_compat;

TEST(Timezone, InitialNamesFollowRecordedTransitions)
{
    // At epoch the sole transition selects EDT. The unused-in-transitions EST type
    // applies before epoch, but Darwin's settzname scans transitions only.
    constexpr u8 block[]{0,    0,    0,    0,    1,      // transition at epoch to type 1
                         0xff, 0xff, 0xb9, 0xb0, 0,   0, // type 0: -18000, EST
                         0xff, 0xff, 0xc7, 0xc0, 1,   4, // type 1: -14400, EDT
                         'E',  'S',  'T',  0,    'E', 'D', 'T', 0};
    std::array<u8, 44 + sizeof(block)> bytes{};
    std::memcpy(bytes.data(), "TZif", 4);
    bytes[35] = 1; // timecnt
    bytes[39] = 2; // typecnt
    bytes[43] = 8; // charcnt
    std::memcpy(bytes.data() + 44, block, sizeof(block));

    int pipe_fds[2];
    ASSERT_EQ(::pipe(pipe_fds), 0);
    const auto written = ::write(pipe_fds[1], bytes.data(), bytes.size());
    ::close(pipe_fds[1]);
    TimezoneRules* rules = nullptr;
    TimezoneNames names{};
    const int error = read_timezone_rules(pipe_fds[0], bytes.size(), &rules, &names);
    ::close(pipe_fds[0]);
    const std::unique_ptr<TimezoneRules, decltype(&std::free)> owner(rules, &std::free);
    ASSERT_EQ(written, static_cast<ssize_t>(bytes.size()));
    ASSERT_EQ(error, 0);
    EXPECT_EQ(names.seconds_west, 14400);
    EXPECT_EQ(names.names[0], nullptr);
    EXPECT_STREQ(names.names[1], "EDT");
    DarwinTm before{};
    ASSERT_EQ(convert_timezone(owner.get(), -1, &before), 0);
    EXPECT_EQ(before.gmtoff, -18000);
    EXPECT_STREQ(before.zone, "EST");
}

TEST(Timezone, ProcessLifetime)
{
    const char* entry = std::getenv("MACCOMPAT_TIMEZONE_GUEST");
    ASSERT_NE(entry, nullptr);
    const auto root = std::filesystem::path(entry).parent_path();
    const auto images = runtime::host_images();
    const auto system =
        std::ranges::find(images, "/usr/lib/libSystem.B.dylib", &macho::HostImage::install_name);
    ASSERT_NE(system, images.end());
    const auto check_size = [&](const char* name, usize size)
    {
        const auto symbol = std::ranges::find(system->symbols, name, &macho::HostSymbol::name);
        ASSERT_NE(symbol, system->symbols.end());
        EXPECT_EQ(symbol->size, size);
    };
    check_size("_timezone", 8);
    check_size("_tzname", 16);
    check_size("_tzset", 0);
    check_size("_localtime_r", 0);
    const auto bind = [&]
    {
        return macho::bind_graph(entry, root, macho::AbsoluteInstallNames::under_provider_root,
                                 images);
    };
    const auto first = bind();
    ASSERT_TRUE(first) << first.error().message;
    const auto second = bind();
    ASSERT_TRUE(second) << second.error().message;
    const auto offset = first->find_export("_timezone");
    const auto names = first->find_export("_tzname");
    const auto tzset = first->find_export("_tzset");
    ASSERT_TRUE(offset && *offset && names && *names && tzset && *tzset);
    char arg0[] = "guest";
    std::array args{arg0, std::getenv("MACCOMPAT_DEFAULT_ABBR"),
                    std::getenv("MACCOMPAT_DEFAULT_HMS")};
    // Observe the host errno boundary directly, using the same process storage and exports
    // as the guest. run_main itself performs other host operations before and after main.
    {
        runtime::GuestProcessVars process(nullptr, entry, args);
        const auto error_slot = first->find_export("___error");
        const auto conversion = first->find_export("_localtime_r");
        ASSERT_TRUE(error_slot && *error_slot && conversion && *conversion);
        const auto get_guest_error = reinterpret_cast<int* (*)()>(*error_slot);
        int* const guest_error = get_guest_error();
        const auto convert = reinterpret_cast<DarwinTm* (*)(const i64*, DarwinTm*)>(*conversion);
        char ny[] = "TZ=America/New_York";
        char missing[] = "TZ=MacCompat/Unavailable";
        char* vector[] = {ny, nullptr};
        *process.variables.environment = vector;
        i64 stamp = 0;
        DarwinTm tm{};
        *guest_error = 97;
        errno = EBUSY;
        auto* result = convert(&stamp, &tm);
        const int success_errno = errno;
        ASSERT_EQ(result, &tm);
        EXPECT_EQ(success_errno, EBUSY);
        EXPECT_EQ(*guest_error, 97);
        vector[0] = missing;
        errno = EBUSY;
        result = convert(&stamp, &tm);
        const int failure_errno = errno;
        EXPECT_EQ(result, nullptr);
        EXPECT_EQ(failure_errno, EBUSY);
        EXPECT_EQ(*guest_error, 2);
        vector[0] = ny;
        const auto read_zone = [&](i64 instant, const char* abbreviation, int sentinel)
        {
            int* const worker_error = get_guest_error();
            ASSERT_NE(worker_error, guest_error);
            constexpr i64 overflow = std::numeric_limits<i64>::max();
            for (int i = 0; i < 64; ++i)
            {
                DarwinTm local{};
                *worker_error = sentinel;
                ASSERT_EQ(convert(&instant, &local), &local);
                EXPECT_STREQ(local.zone, abbreviation);
                EXPECT_EQ(*worker_error, sentinel);
                EXPECT_EQ(convert(&overflow, &local), nullptr);
                EXPECT_EQ(*worker_error, 84);
                EXPECT_STREQ(local.zone, abbreviation);
            }
        };
        {
            const std::jthread summer(read_zone, 1182478260, "EDT", 91);
            const std::jthread winter(read_zone, 1198332540, "EST", 92);
        }
        EXPECT_EQ(*guest_error, 2);
    }
    for (const auto* bound : {&*first, &*second, &*first})
    {
        const auto result = runtime::run_main(*bound, static_cast<int>(args.size()), args.data());
        ASSERT_TRUE(result) << result.error().message;
        ASSERT_EQ(*result, 0);
        EXPECT_EQ(*reinterpret_cast<long*>(*offset), 0);
        const auto slots = reinterpret_cast<const char* const*>(*names);
        EXPECT_STREQ(slots[0], "   ");
        EXPECT_STREQ(slots[1], "   ");
        errno = EBUSY;
        reinterpret_cast<void (*)()>(*tzset)();
        EXPECT_EQ(errno, EBUSY);
        EXPECT_STREQ(std::getenv("TZ"), "Pacific/Honolulu");
        EXPECT_STREQ(std::getenv("TZDIR"), "/no/host/tzdir");
    }
}
} // namespace
