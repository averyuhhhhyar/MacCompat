// SPDX-License-Identifier: GPL-3.0-or-later
extern int vasprintf(char** result, const char* format, __builtin_va_list arguments);
extern int* __error(void);
extern void free(void* memory);
extern int memcmp(const void* left, const void* right, __SIZE_TYPE__ size);

enum
{
    darwin_enomem = 12,
    preserved_errno = 123
};

// Keep both allocations alive while comparing them, including the final NUL.
static int check(const char* expected, int length, const char* format, ...)
{
    char* first = 0;
    char* second = 0;
    __builtin_va_list args, copy;
    __builtin_va_start(args, format);
    __builtin_va_copy(copy, args);
    *__error() = preserved_errno;
    const int first_count = vasprintf(&first, format, copy);
    __builtin_va_end(copy);
    const int second_count = vasprintf(&second, format, args);
    __builtin_va_end(args);
    const int ok = first_count == length && second_count == length && first && second &&
                   first != second && *__error() == preserved_errno &&
                   memcmp(first, expected, (__SIZE_TYPE__)length + 1) == 0 &&
                   memcmp(second, expected, (__SIZE_TYPE__)length + 1) == 0;
    if (second != first)
        free(second);
    free(first);
    return ok;
}

#define CHECK(expected, ...) check(expected, sizeof(expected) - 1, __VA_ARGS__)

static int overflow(const char* format, ...)
{
    char sentinel;
    char* result = &sentinel;
    __builtin_va_list args;
    __builtin_va_start(args, format);
    *__error() = preserved_errno;
    const int count = vasprintf(&result, format, args);
    __builtin_va_end(args);
    return count == -1 && !result && *__error() == darwin_enomem;
}

int main(void)
{
    if (!CHECK("terminating", "terminating") ||
        !CHECK("terminating due to unexpected foreign exception",
               "terminating due to %s foreign exception", "unexpected") ||
        !CHECK("terminating due to uncaught exception of type int",
               "terminating due to %s exception of type %s", "uncaught", "int") ||
        !CHECK("__cxa_guard_acquire failed to acquire mutex", "%s failed to acquire mutex",
               "__cxa_guard_acquire") ||
        !CHECK("__cxa_guard_release failed to release mutex", "%s failed to release mutex",
               "__cxa_guard_release") ||
        !CHECK("__cxa_guard_abort failed to broadcast", "%s failed to broadcast",
               "__cxa_guard_abort") ||
        !CHECK("test.cpp:31: unknown kind", "%s:%d: %s", "test.cpp", 31, "unknown kind") ||
        !CHECK("terminating due to uncaught exception of type Example: %n stays data",
               "terminating due to %s exception of type %s: %s", "uncaught", "Example",
               "%n stays data"))
        return 11;
    if (!CHECK("", "") || !CHECK("A\0B", "A%cB", 0) ||
        !CHECK("123456|123456789|0xcp-3|end",
               "%d%d%d%d%d%d|%.0f%.0f%.0f%.0f%.0f%.0f%.0f%.0f%.0f|%La|%s", 1, 2, 3, 4, 5, 6, 1., 2.,
               3., 4., 5., 6., 7., 8., 9., 1.5L, "end"))
        return 12;
    char long_text[1025];
    for (int i = 0; i < 1024; ++i)
        long_text[i] = 'a' + i % 26;
    long_text[1024] = '\0';
    if (!CHECK(long_text, "%.200s%s", long_text, long_text + 200))
        return 13;
    if (!overflow("prefix:%*s", __INT_MAX__ - 7, ""))
        return 14;
    return 73;
}
