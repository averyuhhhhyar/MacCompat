// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free C program for the launcher: initializer order and arguments, the
// entry point's arguments, exit status, and getpid, write and errno through
// the host libSystem. main returns 0, or a distinct code for each failure.

extern int launch_dep_order;
extern int launch_dep_argument_count;
extern int launch_next_sequence(void);
extern int getpid(void);
extern unsigned int geteuid(void);
extern long write(int descriptor, const void* buffer, unsigned long length);
extern int close(int descriptor);
extern int guest_sscanf(const char* input, const char* format, ...) __asm__("_sscanf")
    __attribute__((format(scanf, 2, 3)));
extern int* __error(void);
extern void* malloc(unsigned long size);
// The alias keeps builtin alignment assumptions out of the invalid-argument probes.
extern void* guest_aligned_alloc(unsigned long alignment,
                                 unsigned long size) __asm__("_aligned_alloc");
extern void* calloc(unsigned long count, unsigned long size);
extern void* realloc(void* pointer, unsigned long size);
extern void free(void* pointer);
extern void* memcpy(void* to, const void* from, unsigned long size);
extern void* memmove(void* to, const void* from, unsigned long size);
extern void* memset(void* to, int value, unsigned long size);
// Capture the Intel return register even though Darwin declares __bzero void.
extern void* bzero_return(void* to, unsigned long size) __asm__("___bzero");
extern int memcmp(const void* left, const void* right, unsigned long size);
extern unsigned long strlen(const char* text);
extern int strcmp(const char* left, const char* right);
extern char* strchr(const char* text, int character);
extern char* strrchr(const char* text, int character);
extern unsigned int arc4random_uniform(unsigned int upper_bound);

static int initializer_order;
static int initializer_arguments_valid;

__attribute__((constructor)) static void initialize(int argc, char** argv, char** envp,
                                                    char** apple, const void* vars)
{
    initializer_arguments_valid = argc >= 1 && argv && argv[0] && !argv[argc] && envp && !*envp &&
                                  apple && *apple && !apple[1] && vars;
    initializer_order = launch_next_sequence();
}

#ifdef LAUNCH_INVALID_PLAN
// An initializer pointer that does not point at code.
static int* const invalid_initializer
    __attribute__((used, section("__DATA,__bad_init,mod_init_funcs"))) = &initializer_order;
#endif

static int same(const char* left, const char* right)
{
    return strcmp(left, right) == 0;
}

static int check_bzero(void)
{
    static const unsigned long lengths[] = {0, 1, 7, 1024};
    _Alignas(16) unsigned char bytes[1030];
    for (unsigned long i = 0; i < sizeof(lengths) / sizeof(lengths[0]); ++i)
    {
        const unsigned long length = lengths[i];
        memset(bytes, 0xA5, sizeof(bytes));
        if (bzero_return(bytes + 3, length) != bytes + 3)
        {
            return 0;
        }
        for (unsigned long j = 0; j < sizeof(bytes); ++j)
        {
            const unsigned char expected = j >= 3 && j < 3 + length ? 0 : 0xA5;
            if (bytes[j] != expected)
            {
                return 0;
            }
        }
    }
    return bzero_return((void*)0, 0) == (void*)0;
}

static int check_uniform_random(void)
{
    if (arc4random_uniform(0) != 0 || arc4random_uniform(1) != 0)
    {
        return 0;
    }
    static const unsigned int bounds[] = {2, 3, 256, 257, 0x80000000U, 0x80000001U, 0xFFFFFFFFU};
    for (unsigned long i = 0; i < sizeof(bounds) / sizeof(bounds[0]); ++i)
    {
        const unsigned int bound = bounds[i];
        for (unsigned int sample = 0; sample < 64; ++sample)
        {
            if (arc4random_uniform(bound) >= bound)
            {
                return 0;
            }
        }
    }
    return 1;
}

// The sizes come from argv so the compiler cannot fold the calls away.
static int check_memory(const char* text)
{
    const unsigned long length = strlen(text);
    char* const copy = malloc(length + 1);
    unsigned long* const zeroed = calloc(length, sizeof(unsigned long));
    if (!copy || !zeroed || length < 4)
    {
        return 0;
    }
    memcpy(copy, text, length + 1);
    int ok = memcmp(copy, text, length + 1) == 0 && zeroed[0] == 0 && zeroed[length - 1] == 0;
    memmove(copy + 1, copy, length - 1);
    ok = ok && copy[0] == text[0] && memcmp(copy + 1, text, length - 1) == 0;
    memset(copy, 'x', length);
    ok = ok && copy[0] == 'x' && copy[length - 1] == 'x' && copy[length] == 0;
    char* const grown = realloc(copy, 4 * length);
    ok = ok && grown && grown[length - 1] == 'x' && grown[length] == 0;
    // Darwin gives a block back for a zero size; glibc alone would not.
    char* const emptied = realloc(grown, length - strlen(text));
    ok = ok && emptied;
    free(emptied);
    free(zeroed);
    return ok && strchr(text, '/') == text + 2 && strrchr(text, '/') == text + length - 2;
}

static int check_scan(const char* version)
{
    const char* const format = "%d.%d.%d";
    int values[5] = {-1, -1, -1, -1, -1};
    int* const error = __error();
    *error = 123;
    if (guest_sscanf(version, format, &values[0], &values[1], &values[2]) != 3 || values[0] != 13 ||
        values[1] != 5 || values[2] != 1 || *error != 123)
    {
        return 25;
    }
    if (guest_sscanf(" +2.-3.beta", format, &values[0], &values[1], &values[2]) != 2 ||
        values[0] != 2 || values[1] != -3 || values[2] != 1 || *error != 123)
    {
        return 26;
    }
    if (guest_sscanf("beta", format, &values[0], &values[1], &values[2]) != 0 ||
        guest_sscanf("", format, &values[0], &values[1], &values[2]) != -1 || values[0] != 2 ||
        values[1] != -3 || values[2] != 1 || *error != 123)
    {
        return 27;
    }
    if (guest_sscanf("1 2 3 4 5", "%d %d %d %d %d", &values[0], &values[1], &values[2], &values[3],
                     &values[4]) != 5 ||
        values[0] != 1 || values[1] != 2 || values[2] != 3 || values[3] != 4 || values[4] != 5 ||
        *error != 123)
    {
        return 28;
    }
    return 0;
}

static int check_aligned_alloc(void)
{
    enum
    {
        darwin_einval = 22,
        darwin_enomem = 12,
        saved_errno = 123
    };
    static const struct request
    {
        unsigned long alignment;
        unsigned long size;
        int expected_errno;
    } cases[] = {
        {8, 16, saved_errno},
        {16, 32, saved_errno},
        {4096, 4096, saved_errno},
        {64, 0, saved_errno},
        {0, 0, darwin_einval},
        {0, 16, darwin_einval},
        {1, 16, darwin_einval},
        {2, 16, darwin_einval},
        {4, 16, darwin_einval},
        {24, 48, darwin_einval},
        {8, 12, darwin_einval},
        {32, 16, darwin_einval},
        // Intel libmalloc checks its two-page size reserve before checking alignment.
        {0, ~0UL - 8192, darwin_einval},
        {0, ~0UL - 8191, darwin_enomem},
    };
    int* const error = __error();
    for (unsigned long i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        const struct request request = cases[i];
        *error = saved_errno;
        unsigned char* const block = guest_aligned_alloc(request.alignment, request.size);
        int ok = *error == request.expected_errno;
        if (request.expected_errno == saved_errno)
        {
            ok = ok && block && (unsigned long)block % request.alignment == 0;
            if (ok && request.size != 0)
            {
                volatile unsigned char* const bytes = block;
                bytes[0] = 0x5a;
                bytes[request.size - 1] = 0xa5;
                ok = bytes[0] == 0x5a && bytes[request.size - 1] == 0xa5;
            }
        }
        else
        {
            ok = ok && !block;
        }
        free(block);
        if (!ok)
        {
            return 50 + (int)i;
        }
    }
    return 0;
}

int main(int argc, char** argv, char** envp, char** apple)
{
    if (launch_dep_order != 1 || initializer_order != 2)
    {
        return 10;
    }
    if (!initializer_arguments_valid || launch_dep_argument_count != argc)
    {
        return 11;
    }
    const char* const name = argc >= 1 ? strrchr(argv[0], '/') : 0;
    if (!name || !same(name, "/LaunchApp") || argv[argc] || !envp || !apple)
    {
        return 12;
    }
    if (argc == 1)
    {
        return 0;
    }
    if (same(argv[1], "status") && argc == 2)
    {
        return 41;
    }
    if (same(argv[1], "pid") && argc == 3)
    {
        int expected = 0;
        for (const char* digit = argv[2]; *digit; ++digit)
        {
            expected = expected * 10 + (*digit - '0');
        }
        return getpid() == expected && expected > 0 ? 0 : 13;
    }
    if (same(argv[1], "euid") && argc == 3)
    {
        unsigned int expected = 0;
        for (const char* digit = argv[2]; *digit; ++digit)
        {
            expected = expected * 10U + (unsigned int)(*digit - '0');
        }
        *__error() = 123;
        return geteuid() == expected && *__error() == 123 ? 0 : 24;
    }
    if (same(argv[1], "write") && argc == 2)
    {
        static const char message[] = "guest wrote this line\n";
        *__error() = 123;
        if (write(1, message, sizeof(message) - 1) != (long)(sizeof(message) - 1) ||
            *__error() != 123)
        {
            return 14;
        }
        // EBADF is 9 on Darwin as well.
        return write(-1, message, 1) == -1 && *__error() == 9 ? 0 : 15;
    }
    if (same(argv[1], "memory") && argc == 3)
    {
        if (!check_memory(argv[2]))
        {
            return 17;
        }
        return check_bzero() ? check_aligned_alloc() : 18;
    }
    if (same(argv[1], "random") && argc == 2)
    {
        return check_uniform_random() ? 0 : 19;
    }
    if (same(argv[1], "scan") && argc == 3)
    {
        return check_scan(argv[2]);
    }
    if (same(argv[1], "close") && argc == 2)
    {
        const int descriptor = 9;
        const int darwin_ebadf = 9;
        static const char message[] = "before close\n";
        if (write(descriptor, message, sizeof(message) - 1) != (long)(sizeof(message) - 1))
        {
            return 20;
        }
        int* const error = __error();
        *error = 123;
        if (close(descriptor) != 0 || *error != 123)
        {
            return 21;
        }
        if (write(descriptor, message, 1) != -1 || *error != darwin_ebadf)
        {
            return 22;
        }
        *error = 123;
        return close(descriptor) == -1 && *error == darwin_ebadf ? 0 : 23;
    }
    return 16;
}
