// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include "../../../compat/runtime/process_vars.hpp"
#include "../../../compat/runtime/timezone_rules.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <thread>

#include <gtest/gtest.h>

namespace
{
using namespace logic_compat;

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
        int* const guest_error = reinterpret_cast<int* (*)()>(*error_slot)();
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
        const auto read_zone = [&](i64 instant, const char* abbreviation)
        {
            for (int i = 0; i < 64; ++i)
            {
                DarwinTm local{};
                ASSERT_EQ(convert(&instant, &local), &local);
                EXPECT_STREQ(local.zone, abbreviation);
            }
        };
        const std::jthread summer(read_zone, 1182478260, "EDT");
        const std::jthread winter(read_zone, 1198332540, "EST");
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
