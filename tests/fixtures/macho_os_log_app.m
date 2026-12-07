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
typedef unsigned long long SignpostID;
extern SignpostID os_signpost_id_generate(id);
extern _Bool os_signpost_enabled(id);
extern void _os_signpost_emit_with_name_impl(const void*, id, unsigned char, SignpostID,
                                             const char*, const char*, unsigned char*, unsigned);

static const char image;

#define EMIT(function, log, type, format, value)                                                   \
    do                                                                                             \
    {                                                                                              \
        unsigned char data[__builtin_os_log_format_buffer_size(format, value)];                    \
        __builtin_os_log_format(data, format, value);                                              \
        function(&image, log, type, format, data, sizeof(data));                                   \
    } while (0)

#define SIGNPOST(type, number, format, value)                                                      \
    do                                                                                             \
    {                                                                                              \
        unsigned char data[__builtin_os_log_format_buffer_size(format, value)];                    \
        __builtin_os_log_format(data, format, value);                                              \
        _os_signpost_emit_with_name_impl(&image, log, type, number, "section_scan", format, data,  \
                                         sizeof(data));                                            \
    } while (0)

static int check_signposts(id foreign, _Bool tracing)
{
    id log = os_log_create("com.apple.swift", "SectionScan");
    const SignpostID first = os_signpost_id_generate(log);
    const SignpostID second = os_signpost_id_generate(log);
    const SignpostID exclusive = 0xeeeeb0b5b2b2eeeeULL;
    if (!log || !first || !second || first == second || first == ~0ULL || second == ~0ULL ||
        first == exclusive || second == exclusive || os_signpost_enabled(log) != tracing ||
        os_signpost_enabled(0) || os_signpost_enabled(foreign) ||
        os_signpost_id_generate(0) != ~0ULL || os_signpost_id_generate(foreign) != ~0ULL)
    {
        return 5;
    }

    SIGNPOST(1, first, "metadata scan for %s", "PRIVATE TYPE NAME");
    SIGNPOST(1, second, "metadata scan for %s", "PRIVATE TYPE NAME");
    SIGNPOST(2, first, "result=%p", (void*)0x123456789abcdef0ULL);
    SIGNPOST(2, second, "result=%p", (void*)0);

    // A caller may also supply an address as an ID, or explicitly request an exclusive interval.
    const SignpostID address = (SignpostID)&image;
    SIGNPOST(1, address, "metadata scan for %s", "PRIVATE TYPE NAME");
    SIGNPOST(2, address, "result=%p", (void*)0);
    SIGNPOST(1, exclusive, "metadata scan for %s", "PRIVATE TYPE NAME");
    SIGNPOST(2, exclusive, "result=%p", (void*)0);
    id other = os_log_create("com.apple.swift", "OtherScan");
    unsigned char no_arguments[] = {0, 0};
    _os_signpost_emit_with_name_impl(&image, other, 1, address, "section_scan", "no arguments",
                                     no_arguments, sizeof(no_arguments));
    _os_signpost_emit_with_name_impl(&image, other, 2, address, "section_scan", "no arguments",
                                     no_arguments, sizeof(no_arguments));
    SIGNPOST(0, first, "event %s", "PRIVATE TYPE NAME");

    SIGNPOST(1, 0, "metadata scan for %s", "INVALID ID");
    SIGNPOST(2, ~0ULL, "result=%p", (void*)1);
    SIGNPOST(3, first, "metadata scan for %s", "UNKNOWN TYPE");
    SIGNPOST(1, first, "private=%{private}s", "PRIVATE TYPE NAME");
    unsigned char record[13] = {0, 1, 0, 8};
    _os_signpost_emit_with_name_impl(&image, log, 2, first, "truncated", "result=%p", record, 11);
    _os_signpost_emit_with_name_impl(&image, log, 2, first, "trailing", "result=%p", record, 13);
    _os_signpost_emit_with_name_impl(&image, log, 1, first, "mismatch", "scan %s", record, 12);
    _os_signpost_emit_with_name_impl(&image, log, 2, first, "bad\nname", "result=%p", record, 12);
    _os_signpost_emit_with_name_impl(&image, log, 2, first, "bad\u2028name", "result=%p", record,
                                     12);
    _os_signpost_emit_with_name_impl(&image, log, 2, first, "section_scan", "bad\u2029result=%p",
                                     record, 12);
    _os_signpost_emit_with_name_impl(&image, log, 0, first, "bad\xc2\x85name", "no arguments",
                                     no_arguments, sizeof(no_arguments));
    _os_signpost_emit_with_name_impl(&image, foreign, 2, first, "foreign", "result=%p", record, 12);
    _os_signpost_emit_with_name_impl(&image, log, 2, first, 0, "result=%p", record, 12);
    return 0;
}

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
    const _Bool info = mode == 'i' || mode == 't';
    if (os_log_type_enabled(log, 0x00) != info || os_log_type_enabled(log, 0x01) != info ||
        os_log_type_enabled(log, 0x10) != (mode != 'o') ||
        os_log_type_enabled(log, 0x11) != (mode != 'o') ||
        os_log_type_enabled(log, 0x02) != (mode == 't') || os_log_type_enabled(log, 0x03) ||
        os_log_type_enabled(foreign, 0x10) || os_log_type_enabled(0, 0x10))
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
    return check_signposts(foreign, mode == 't');
}
