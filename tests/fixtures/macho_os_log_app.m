// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)new;
@end

extern id os_log_create(const char* subsystem, const char* category)
    __attribute__((ns_returns_retained));
extern _Bool os_log_type_enabled(id log, unsigned char type);
extern void _os_log_impl(const void*, id, unsigned char, const char*, unsigned char*, unsigned);
extern void _os_log_error_impl(const void*, id, unsigned char, const char*, unsigned char*,
                               unsigned);

static const char image;

#define EMIT(function, log, type, format, value)                                                   \
    do                                                                                             \
    {                                                                                              \
        unsigned char data[__builtin_os_log_format_buffer_size(format, value)];                    \
        __builtin_os_log_format(data, format, value);                                              \
        function(&image, log, type, format, data, sizeof(data));                                   \
    } while (0)

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        return 1;
    }
    const char mode = argv[1][0];
    char category[] = "updates";
    __weak id cached;
    @autoreleasepool
    {
        id initial = os_log_create("fixture.sparkle", category);
        if (!initial)
        {
            return 2;
        }
        cached = initial;
    }
    category[0] = 'X';
    id log = os_log_create("fixture.sparkle", "updates");
    if (!log || log != cached || log == os_log_create("fixture.sparkle", category) ||
        log == os_log_create("another", "updates") || os_log_create(0, category) ||
        os_log_create("fixture.sparkle", 0))
    {
        return 3;
    }
    id foreign = [NSObject new];
    if (os_log_type_enabled(log, 0x00) != (mode == 'i') ||
        os_log_type_enabled(log, 0x01) != (mode == 'i') ||
        os_log_type_enabled(log, 0x10) != (mode != 'o') ||
        os_log_type_enabled(log, 0x11) != (mode != 'o') || os_log_type_enabled(log, 0x02) ||
        os_log_type_enabled(log, 0x03) || os_log_type_enabled(foreign, 0x10) ||
        os_log_type_enabled(0, 0x10))
    {
        return 4;
    }
    EMIT(_os_log_impl, log, 0x00, "%{public}@", @"update {available} at 100%");
    EMIT(_os_log_error_impl, log, 0x10, "%{public}@", @"request failed");
    EMIT(_os_log_error_impl, log, 0x10, "%{public}@", (id)0);
    EMIT(_os_log_error_impl, log, 0x10, "%{private}@", @"PRIVATE MESSAGE");
    EMIT(_os_log_error_impl, log, 0x10, "%@", @"DEFAULT PRIVATE MESSAGE");
    EMIT(_os_log_error_impl, log, 0x10, "%{public}s", "UNSUPPORTED MESSAGE");
    EMIT(_os_log_error_impl, log, 0x10, "%{public}@", foreign);
    EMIT(_os_log_error_impl, foreign, 0x10, "%{public}@", @"FOREIGN HANDLE");
    EMIT(_os_log_impl, log, 0x02, "%{public}@", @"DISABLED DEBUG");
    EMIT(_os_log_impl, log, 0x03, "%{public}@", @"UNKNOWN LEVEL");

    unsigned char truncated[] = {0x02, 0x01, 0x42, 0x08};
    _os_log_error_impl(&image, log, 0x10, "%{public}@", truncated, sizeof(truncated));
    unsigned char wrong_item[12] = {0x02, 0x01, 0x41, 0x08};
    _os_log_error_impl(&image, log, 0x10, "%{public}@", wrong_item, sizeof(wrong_item));
    return 0;
}
