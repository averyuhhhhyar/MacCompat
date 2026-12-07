// SPDX-License-Identifier: GPL-3.0-or-later
extern int saw_late_image(void);
extern int __cxa_atexit(void (*handler)(void*), void* argument, void* dso);
extern void objc_addLoadImageFunc(void (*function)(const void*));
static int observed;
static int teardown_headers;

static void count_header(const void* header)
{
    if (!header || *(const unsigned*)header != 0xfeedfacf)
    {
        __builtin_trap();
    }
    ++teardown_headers;
}

static void check_teardown(void* unused)
{
    (void)unused;
    objc_addLoadImageFunc(count_header);
    if (teardown_headers != 3) // early, blank, and the executable
    {
        __builtin_trap();
    }
}

__attribute__((objc_root_class))
@interface NSObject
@end
@interface NotificationProbe : NSObject
@end
@implementation NotificationProbe
+ (void)load
{
    observed = saw_late_image();
}
@end

SEL sentinel(void)
{
    return @selector(notificationSentinel);
}

int main(void)
{
    return observed && saw_late_image() && __cxa_atexit(check_teardown, 0, 0) == 0 ? 73 : 1;
}
