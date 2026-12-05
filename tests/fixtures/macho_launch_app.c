// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free C program for the launcher: initializer order and arguments, the
// entry point's arguments, exit status, and getpid, write and errno through
// the host libSystem. main returns 0, or a distinct code for each failure.

extern int launch_dep_order;
extern int launch_dep_argument_count;
extern int launch_next_sequence(void);
extern int getpid(void);
extern long write(int descriptor, const void* buffer, unsigned long length);
extern int* __error(void);
extern void* malloc(unsigned long size);
extern void* calloc(unsigned long count, unsigned long size);
extern void* realloc(void* pointer, unsigned long size);
extern void free(void* pointer);
extern void* memcpy(void* to, const void* from, unsigned long size);
extern void* memmove(void* to, const void* from, unsigned long size);
extern void* memset(void* to, int value, unsigned long size);
extern int memcmp(const void* left, const void* right, unsigned long size);
extern unsigned long strlen(const char* text);
extern int strcmp(const char* left, const char* right);
extern char* strchr(const char* text, int character);
extern char* strrchr(const char* text, int character);

static int initializer_order;
static int initializer_arguments_valid;

__attribute__((constructor)) static void initialize(int argc, char** argv, char** envp,
                                                    char** apple, const void* vars)
{
    initializer_arguments_valid =
        argc >= 1 && argv && argv[0] && !argv[argc] && envp && !*envp && apple && !*apple && !vars;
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
        return check_memory(argv[2]) ? 0 : 17;
    }
    return 16;
}
