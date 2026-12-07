// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    struct TimezoneRules;

    struct DarwinTm
    {
        int sec, min, hour, mday, mon, year, wday, yday, isdst;
        long gmtoff;
        const char* zone;
    };

    struct TimezoneNames
    {
        long seconds_west;
        const char* names[2];
    };

    // Names borrow the returned rules (released with free). A missing type has a null name.
    int read_timezone_rules(int fd, int64_t size, struct TimezoneRules** rules,
                            struct TimezoneNames* names);
    // Null rules select the explicit empty-TZ UTC clock.
    int convert_timezone(const struct TimezoneRules* rules, int64_t stamp, struct DarwinTm* result);

#ifdef __cplusplus
}
#endif
