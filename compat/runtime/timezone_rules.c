// SPDX-License-Identifier: GPL-3.0-or-later
#include "timezone_rules.h"

#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

// Use the same integer-time TZif implementation as GNUstep's NSTimeZone, without
// entering Foundation or consulting its cached system timezone in a libc call.
#define HAVE_UNISTD_H 1
#define HAVE_STDINT_H 1
#define TZ_ABBR_MAX_LEN 255
typedef unsigned char BOOL;
#include <tzdb.h>

struct TimezoneRules
{
    struct state data;
};

static int read_tzif(int fd, size_t size, struct state* zone, union local_storage* scratch)
{
    char* bytes = scratch->u.u.buf;
    size_t pos = 0;
    while (pos < size)
    {
        ssize_t n = read(fd, bytes + pos, size - pos);
        if (n < 0 && errno == EINTR)
        {
            continue;
        }
        if (n <= 0)
        {
            return n < 0 ? errno : EIO;
        }
        pos += (size_t)n;
    }
    if (memcmp(bytes, "TZif", 4) != 0 || (bytes[4] != '\0' && bytes[4] != '2' && bytes[4] != '3'))
    {
        return EINVAL;
    }
    return tzloadbody1(NULL, zone, true, scratch, (ssize_t)size);
}

int read_timezone_rules(int fd, int64_t size, struct TimezoneRules** rules,
                        struct TimezoneNames* names)
{
    union local_storage* scratch;
    if (size < (int64_t)sizeof(struct tzhead) || size > (int64_t)sizeof(scratch->u.u.buf))
    {
        return EINVAL;
    }
    struct TimezoneRules* parsed = calloc(1, sizeof(*parsed));
    scratch = calloc(1, sizeof(*scratch));
    int error = parsed && scratch ? read_tzif(fd, (size_t)size, &parsed->data, scratch) : ENOMEM;
    free(scratch);
    if (error)
    {
        free(parsed);
        return error;
    }
    struct state* zone = &parsed->data;
    scrub_abbrs(zone);
    *names = (struct TimezoneNames){0};
    // Darwin selects the last observed transition of each kind, not type-table order.
    int count = zone->timecnt ? zone->timecnt : 1;
    for (int i = count - 1; i >= 0 && !(names->names[0] && names->names[1]); --i)
    {
        int index = zone->timecnt ? zone->types[i] : zone->defaulttype;
        const struct _ttinfo* type = &zone->ttis[index];
        if (!names->names[type->tt_isdst])
        {
            names->names[type->tt_isdst] = zone->chars + type->tt_desigidx;
            if (!type->tt_isdst)
            {
                names->seconds_west = -type->tt_utoff;
            }
        }
        if (i == 0 && !names->names[0])
        {
            // Darwin uses this offset but leaves the unobserved standard name unspecified.
            names->seconds_west = -type->tt_utoff;
        }
    }
    *rules = parsed;
    return 0;
}

int convert_timezone(const struct TimezoneRules* rules, int64_t stamp, struct DarwinTm* result)
{
    static const struct state empty_tz = {.typecnt = 1, .chars = "UTC"};
    // Leave headroom for tzdb.h's signed-int calendar year and 400-year extrapolation.
    const int64_t max_seconds = ((INT_MAX - 4000LL) / 400) * SECSPERREPEAT;
    if (stamp < -max_seconds || stamp > max_seconds)
    {
        return EOVERFLOW;
    }
    time_t seconds = stamp;
    gstm value;
    if (!localsub(rules ? &rules->data : &empty_tz, &seconds, 0, &value))
    {
        return EOVERFLOW;
    }
    *result = (struct DarwinTm){value.tm_sec,   value.tm_min,    value.tm_hour, value.tm_mday,
                                value.tm_mon,   value.tm_year,   value.tm_wday, value.tm_yday,
                                value.tm_isdst, value.tm_gmtoff, value.tm_zone};
    return 0;
}
