// SPDX-License-Identifier: GPL-3.0-or-later
struct guest_tm
{
    int sec, min, hour, mday, mon, year, wday, yday, isdst;
    long gmtoff;
    char* zone;
};

extern char*** _NSGetEnviron(void);
extern int* __error(void);
extern long timezone;
extern char* tzname[2];
extern void tzset(void);
extern struct guest_tm* localtime_r(const long*, struct guest_tm*);
extern int strcmp(const char*, const char*);
extern char* strcpy(char*, const char*);
extern int __cxa_atexit(void (*)(void*), void*, void*);
extern long write(int, const void*, unsigned long);

_Static_assert(sizeof(long) == 8 && sizeof(tzname) == 16, "Intel data exports");
_Static_assert(sizeof(struct guest_tm) == 56 && _Alignof(struct guest_tm) == 8, "Intel tm");
_Static_assert(__builtin_offsetof(struct guest_tm, isdst) == 32, "Intel isdst");
_Static_assert(__builtin_offsetof(struct guest_tm, gmtoff) == 40, "Intel gmtoff");
_Static_assert(__builtin_offsetof(struct guest_tm, zone) == 48, "Intel zone");

static int same(const char* text, const char* expected)
{
    return text && strcmp(text, expected) == 0;
}

static int fresh;
__attribute__((constructor)) static void initialize_zone(void)
{
    char*** slot = _NSGetEnviron();
    fresh =
        slot && *slot && !**slot && !timezone && same(tzname[0], "   ") && same(tzname[1], "   ");
    tzset();
}

static int ny_time(long stamp, int hour, int min, int sec, int yday, int dst)
{
    struct guest_tm tm;
    const char* name = dst ? "EDT" : "EST";
    return localtime_r(&stamp, &tm) == &tm && tm.year == 107 && tm.hour == hour && tm.min == min &&
           tm.sec == sec && tm.yday == yday && tm.isdst == dst && same(tm.zone, name) &&
           tm.gmtoff == (dst ? -14400 : -18000) && same(tzname[dst], name) && timezone == 18000;
}

static void late_check(void* saved)
{
    long stamp = 0;
    struct guest_tm tm;
    if (same(saved, "EST") && localtime_r(&stamp, &tm) == &tm && same(tm.zone, "+0530") &&
        timezone == -20700 && same(tzname[0], "+0530"))
    {
        static const char passed[] = "timezone exit callback\n";
        write(1, passed, sizeof(passed) - 1);
    }
}

int main(int argc, char** argv)
{
    static char* env[2];
    char*** slot = _NSGetEnviron();
    if (argc != 3 || !fresh)
    {
        return 10;
    }
    long solstice = 1182478260;
    struct guest_tm tm;
    if (localtime_r(&solstice, &tm) != &tm || !same(tm.zone, argv[1]) ||
        tm.hour != 10 * (argv[2][0] - '0') + argv[2][1] - '0' ||
        tm.min != 10 * (argv[2][2] - '0') + argv[2][3] - '0' ||
        tm.sec != 10 * (argv[2][4] - '0') + argv[2][5] - '0')
    {
        return 11;
    }
    static char setting[32];
    env[0] = strcpy(setting, "TZ=:US/Eastern");
    *slot = env;
    *__error() = 97;
    tzset();
    if (timezone != 18000 || !same(tzname[0], "EST") || !same(tzname[1], "EDT") || *__error() != 97)
    {
        return 12;
    }
    char* borrowed_est = tzname[0];
    if (!ny_time(1173596399, 1, 59, 59, 69, 0) || !ny_time(1173596400, 3, 0, 0, 69, 1) ||
        !ny_time(1194155999, 1, 59, 59, 307, 1) || !ny_time(1194156000, 1, 0, 0, 307, 0) ||
        !ny_time(solstice, 22, 11, 0, 171, 1) || !ny_time(1198332540, 9, 9, 0, 355, 0))
    {
        return 13;
    }
    char* borrowed_edt = tzname[1];
    env[0] = "TZ=GMT";
    tzset();
    if (timezone || !same(tzname[0], "GMT"))
    {
        return 26;
    }
    env[0] = "TZ=:/usr/share/zoneinfo/US/Eastern";
    tzset();
    if (timezone != 18000 || tzname[0] != borrowed_est || tzname[1] != borrowed_edt)
    {
        return 24;
    }
    env[0] = setting;
    tzset();
    setting[3] = '\0';
    tzset();
    if (timezone || !same(tzname[0], "   ") || !same(tzname[1], "   ") ||
        localtime_r(&solstice, &tm) != &tm || tm.gmtoff || tm.isdst || !same(tm.zone, "UTC") ||
        tm.hour != 2 || tm.min != 11 || tm.sec != 0 || !same(tzname[0], "UTC"))
    {
        return 14;
    }
    env[0] = "TZ=GMT";
    tzset();
    if (timezone || localtime_r(&solstice, &tm) != &tm || !same(tm.zone, "GMT"))
    {
        return 15;
    }
    char* const saved_gmt = tm.zone;
    env[0] = "TZ=MacCompat/Not_A_Zone";
    tzset();
    if (*__error() != 2 || !same(tzname[0], "   ") || localtime_r(&solstice, &tm) ||
        *__error() != 2 || tm.zone != saved_gmt)
    {
        return 16;
    }
    env[0] = "TZ=../etc/passwd";
    if (localtime_r(&solstice, &tm) || *__error() != 22)
    {
        return 17;
    }
    env[0] = "TZ=:/usr/share/zoneinfo-other/GMT";
    if (localtime_r(&solstice, &tm) || *__error() != 22)
    {
        return 25;
    }
    env[0] = "TZ=America";
    if (localtime_r(&solstice, &tm) || *__error() != 22)
    {
        return 18;
    }
    static char oversized[1030] = "TZ=";
    for (unsigned i = 3; i + 1 < sizeof(oversized); ++i)
    {
        oversized[i] = 'Z';
    }
    env[0] = oversized;
    if (localtime_r(&solstice, &tm) || *__error() != 63 || localtime_r(0, &tm) ||
        *__error() != 14 || localtime_r(&solstice, 0) || *__error() != 14)
    {
        return 19;
    }
    env[0] = "TZ=Pacific/Honolulu";
    tzset();
    if (timezone != 36000 || !same(tzname[1], "HPT") || localtime_r(&solstice, &tm) != &tm ||
        !same(tm.zone, "HST") || tm.isdst || !same(tzname[1], "HPT"))
    {
        return 23;
    }
    env[0] = "TZ=Asia/Kathmandu";
    long epoch = 0;
    if (localtime_r(&epoch, &tm) != &tm || tm.gmtoff != 19800 || tm.hour != 5 || tm.min != 30 ||
        tm.year != 70 || tm.mon != 0 || tm.mday != 1 || tm.wday != 4 || tm.yday || tm.isdst ||
        !same(tm.zone, "+0530") || !same(tzname[0], "+0530") || !same(tzname[1], "   ") ||
        timezone != -20700 || !same(borrowed_est, "EST") || !same(borrowed_edt, "EDT"))
    {
        return 20;
    }
    const long bounds[] = {__LONG_MAX__, -__LONG_MAX__ - 1};
    for (unsigned i = 0; i < 2; ++i)
    {
        if (localtime_r(&bounds[i], &tm) || *__error() != 84 || !same(tm.zone, "+0530") ||
            tm.gmtoff != 19800)
        {
            return 21;
        }
    }
    return __cxa_atexit(late_check, borrowed_est, 0) ? 22 : 0;
}
