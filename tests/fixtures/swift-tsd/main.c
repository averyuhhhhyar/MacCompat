// SPDX-License-Identifier: GPL-3.0-or-later
typedef unsigned long pthread_key_t;
typedef void (*destructor_t)(void*);
extern int pthread_key_init_np(int, destructor_t);
extern int pthread_key_create(pthread_key_t*, destructor_t);
extern int pthread_key_delete(pthread_key_t);
extern int pthread_setspecific(pthread_key_t, const void*);
extern void* pthread_getspecific(pthread_key_t);
extern void dispatch_once_f(long*, void*, void (*)(void*));
extern int* __error(void);
extern _Noreturn void __assert_rtn(const char*, const char*, int, const char*);
extern int run_worker(int (*fn)(void));

_Static_assert(sizeof(int) == 4 && sizeof(pthread_key_t) == 8 && sizeof(long) == 8, "Darwin LP64");
#define CHECK(test)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(test))                                                                               \
            __assert_rtn(__func__, __FILE__, __LINE__, #test);                                     \
    } while (0)

enum
{
    swift_runtime_key = 100,
    darwin_einval = 22,
    darwin_enotsup = 45
};

static pthread_key_t dynamic_key;
static long once;
static char launcher, worker;
static int init_calls, dynamic_calls, reserved_calls;
static _Thread_local int worker_marker;

static void unexpected(void* value)
{
    (void)value;
    __assert_rtn(__func__, __FILE__, __LINE__, "unexpected destructor");
}

static void destroy_dynamic(void* value)
{
    CHECK(worker_marker && value == &worker);
    CHECK(pthread_getspecific(dynamic_key) == 0 && pthread_getspecific(swift_runtime_key) == value);
    CHECK(dynamic_calls == reserved_calls && dynamic_calls < 4);
    ++dynamic_calls;
}

static void destroy_reserved(void* value)
{
    CHECK(worker_marker && value == &worker);
    CHECK(pthread_getspecific(dynamic_key) == 0 && pthread_getspecific(swift_runtime_key) == 0);
    CHECK(dynamic_calls == reserved_calls + 1);
    ++reserved_calls;
    CHECK(pthread_setspecific(dynamic_key, value) == 0);
    CHECK(pthread_setspecific(swift_runtime_key, value) == 0);
}

static void install(void* key)
{
    CHECK(++init_calls == 1);
    CHECK(pthread_key_init_np(*(const int*)key, destroy_reserved) == 0);
}

static void* get_context(void* new_value)
{
    void* current = pthread_getspecific(swift_runtime_key);
    if (!current)
    {
        int key = swift_runtime_key;
        dispatch_once_f(&once, &key, install);
        CHECK(pthread_setspecific(key, new_value) == 0);
        current = new_value;
    }
    return current;
}

static int use_key(void)
{
    worker_marker = 1;
    CHECK(!pthread_getspecific(swift_runtime_key));
    CHECK(get_context(&worker) == &worker && get_context(&launcher) == &worker);
    CHECK(!pthread_getspecific(dynamic_key));
    CHECK(pthread_setspecific(dynamic_key, &worker) == 0);
    return 0;
}

static int use_without_destructor(void)
{
    CHECK(!pthread_getspecific(swift_runtime_key));
    CHECK(pthread_setspecific(swift_runtime_key, &worker) == 0);
    CHECK(pthread_getspecific(swift_runtime_key) == &worker);
    return 0;
}

static void check_boundaries(void)
{
    const int invalid[] = {-1, 0, 9, 256, 767, 768};
    const int other_static[] = {10, 99, 101, 109, 255};
    for (unsigned i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        CHECK(pthread_key_init_np(invalid[i], unexpected) == darwin_einval);
    for (unsigned i = 0; i < sizeof other_static / sizeof *other_static; ++i)
    {
        CHECK(pthread_key_init_np(other_static[i], unexpected) == darwin_enotsup);
        CHECK(pthread_setspecific(other_static[i], &launcher) != 0);
        CHECK(!pthread_getspecific(other_static[i]));
    }
    pthread_key_t wide = (1UL << 32) + swift_runtime_key;
    CHECK(pthread_setspecific(wide, &worker) == darwin_einval && !pthread_getspecific(wide));
    CHECK(pthread_key_delete(wide) == darwin_einval);
    CHECK(pthread_key_delete(swift_runtime_key) == darwin_einval);
}

int main(int argc, char** argv)
{
    CHECK(argc == 2);
    char mode = argv[1][0];
    *__error() = 87;
    CHECK(!pthread_getspecific(swift_runtime_key));
    CHECK(pthread_key_create(&dynamic_key, destroy_dynamic) == 0 && dynamic_key == 256);
    if (mode == 'd')
    {
        CHECK(get_context(&launcher) == &launcher && get_context(&worker) == &launcher);
        CHECK(pthread_key_init_np(swift_runtime_key, unexpected) == 0);
        check_boundaries();
        CHECK(run_worker(use_key) == 0 && init_calls == 1);
        CHECK(dynamic_calls == 4 && reserved_calls == 4);
    }
    else
    {
        if (mode == 'n')
            CHECK(pthread_key_init_np(swift_runtime_key, 0) == 0);
        else if (mode == 'z')
            CHECK(pthread_setspecific(swift_runtime_key, 0) == 0);
        else
        {
            CHECK(mode == 'v');
            CHECK(pthread_setspecific(swift_runtime_key, &launcher) == 0);
        }
        CHECK(pthread_key_init_np(swift_runtime_key, unexpected) == 0);
        CHECK(pthread_setspecific(swift_runtime_key, &launcher) == 0);
        CHECK(run_worker(use_without_destructor) == 0);
    }
    CHECK(pthread_getspecific(swift_runtime_key) == &launcher);
    CHECK(pthread_key_delete(dynamic_key) == 0 && *__error() == 87);
    return 73;
}
