// SPDX-License-Identifier: GPL-3.0-or-later

// libpthread-514.100.2: pthread/pthread_impl.h and sys/_pthread/_pthread_types.h (LP64).
typedef struct
{
    long signature;
    char opaque[56];
} GuestMutex;

typedef struct
{
    long signature;
    char opaque[40];
} GuestCond;

_Static_assert(sizeof(GuestMutex) == 64 && _Alignof(GuestMutex) == 8, "Intel pthread_mutex_t");
_Static_assert(sizeof(GuestCond) == 48 && _Alignof(GuestCond) == 8, "Intel pthread_cond_t");

extern int pthread_mutex_lock(GuestMutex*);
extern int pthread_mutex_unlock(GuestMutex*);
extern int pthread_cond_wait_nocancel(GuestCond*,
                                      GuestMutex*) __asm__("_pthread_cond_wait$NOCANCEL");
extern int pthread_cond_broadcast(GuestCond*);
extern int* __error(void);
extern int* _NSGetArgc(void);
extern char*** _NSGetArgv(void);
extern void run_waiters(int (*worker)(int), int (*broadcaster)(void));

static GuestMutex mutex = {0x32AAABA7, {0}};
static GuestCond condition = {0x3CB0B1BB, {0}};
enum
{
    darwin_einval = 22
};
static _Atomic int waiting_phase[2];
static int phase, release_phase, completed;
static int* launch_argc;
static char*** launch_argv;

static int worker(int index)
{
    if (_NSGetArgc() != launch_argc || _NSGetArgv() != launch_argv)
    {
        return __LINE__;
    }
    const int marker = 81 + index;
    int* const error = __error();
    *error = marker;
    if (pthread_mutex_lock(&mutex) != 0)
    {
        return __LINE__;
    }
    while (phase < release_phase)
    {
        waiting_phase[index] = phase;
        if (pthread_cond_wait_nocancel(&condition, &mutex) != 0 || *error != marker)
        {
            return __LINE__;
        }
    }
    ++completed;
    if (pthread_mutex_unlock(&mutex) != 0 || *error != marker)
    {
        return __LINE__;
    }
    return 0;
}

static int broadcaster(void)
{
    for (int before = 0; before < release_phase; ++before)
    {
        while (waiting_phase[0] != before || waiting_phase[1] != before)
        {
            __builtin_ia32_pause();
        }
        // Each worker still held mutex when it announced this phase. Acquiring it here
        // means even the last one has released it through cond_wait.
        if (pthread_mutex_lock(&mutex) != 0 || completed != 0)
        {
            return __LINE__;
        }
        ++phase;
        // Intel libc++abi guard release/abort unlock the mutex before broadcasting.
        if (pthread_mutex_unlock(&mutex) != 0 || pthread_cond_broadcast(&condition) != 0)
        {
            return __LINE__;
        }
    }
    return 0;
}

static GuestMutex other_mutex = {0x32AAABA7, {0}};
enum
{
    first_wait = 1,
    checking_busy_condition,
    other_wait,
    first_wait_again
};
static _Atomic int reuse_stage;
static int first_releases, other_released;

#define REQUIRE(check)                                                                             \
    do                                                                                             \
    {                                                                                              \
        if (!(check))                                                                              \
        {                                                                                          \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

static void await_stage(int stage)
{
    while (reuse_stage < stage)
    {
        __builtin_ia32_pause();
    }
}

static int reuse_worker(int index)
{
    if (index == 0)
    {
        REQUIRE(pthread_mutex_lock(&mutex) == 0);
        for (int pass = 1; pass <= 2; ++pass)
        {
            reuse_stage = pass == 1 ? first_wait : first_wait_again;
            do
            {
                REQUIRE(pthread_cond_wait_nocancel(&condition, &mutex) == 0);
            } while (first_releases < pass);
        }
        REQUIRE(pthread_mutex_unlock(&mutex) == 0);
        return 0;
    }

    await_stage(first_wait);
    REQUIRE(pthread_mutex_lock(&mutex) == 0);
    REQUIRE(pthread_mutex_lock(&other_mutex) == 0);
    *__error() = 83;
    reuse_stage = checking_busy_condition;
    REQUIRE(pthread_cond_wait_nocancel(&condition, &other_mutex) == darwin_einval);
    REQUIRE(*__error() == 83);
    first_releases = 1;
    REQUIRE(pthread_cond_broadcast(&condition) == 0);
    // The first waiter cannot reacquire mutex yet. The failed call retained
    // other_mutex, which can now be used with this same condition without relocking.
    reuse_stage = other_wait;
    do
    {
        REQUIRE(pthread_cond_wait_nocancel(&condition, &other_mutex) == 0);
    } while (!other_released);
    REQUIRE(pthread_mutex_unlock(&other_mutex) == 0);
    REQUIRE(pthread_mutex_unlock(&mutex) == 0);
    return 0;
}

static int reuse_broadcaster(void)
{
    await_stage(checking_busy_condition);
    REQUIRE(pthread_mutex_lock(&other_mutex) == 0);
    // Parking on the wrong mutex would have released it before the legal rebind.
    REQUIRE(reuse_stage == other_wait);
    other_released = 1;
    REQUIRE(pthread_cond_broadcast(&condition) == 0);
    REQUIRE(pthread_mutex_unlock(&other_mutex) == 0);
    await_stage(first_wait_again);
    REQUIRE(pthread_mutex_lock(&mutex) == 0);
    first_releases = 2;
    REQUIRE(pthread_mutex_unlock(&mutex) == 0);
    REQUIRE(pthread_cond_broadcast(&condition) == 0);
    return 0;
}

static int check_direct_errors(void)
{
    enum
    {
        preserved = 123
    };
    static GuestMutex bad_mutex = {0x1234, {0}};
    static GuestCond bad_condition = {0x1234, {0}};
    static GuestCond unused_condition = {0x3CB0B1BB, {0}};
    int* const error = __error();
    *error = preserved;
    if (pthread_cond_broadcast(&unused_condition) != 0 || pthread_cond_broadcast(&condition) != 0 ||
        *error != preserved)
    {
        return __LINE__;
    }
    if (pthread_mutex_lock(&bad_mutex) != darwin_einval ||
        pthread_mutex_unlock(&bad_mutex) != darwin_einval || *error != preserved)
    {
        return __LINE__;
    }
    if (pthread_cond_broadcast(&bad_condition) != darwin_einval ||
        pthread_cond_wait_nocancel(&condition, &bad_mutex) != darwin_einval || *error != preserved)
    {
        return __LINE__;
    }
    if (pthread_mutex_lock(&mutex) != 0 ||
        pthread_cond_wait_nocancel(&bad_condition, &mutex) != darwin_einval ||
        pthread_mutex_unlock(&mutex) != 0 || *error != preserved)
    {
        return __LINE__;
    }
    return 0;
}

int main(int argc, char** argv)
{
    launch_argc = _NSGetArgc();
    launch_argv = _NSGetArgv();
    REQUIRE(launch_argc && *launch_argc == argc && launch_argv && *launch_argv == argv);
    int* const error = __error();
    *error = 97;
    // First release both waiters with one broadcast. Then wake them while the
    // predicate is still false and require both to re-enter wait before releasing them.
    for (release_phase = 1; release_phase <= 2; ++release_phase)
    {
        phase = 0;
        completed = 0;
        waiting_phase[0] = -1;
        waiting_phase[1] = -1;
        run_waiters(worker, broadcaster);
        if (completed != 2 || *error != 97)
        {
            return __LINE__;
        }
    }
    run_waiters(reuse_worker, reuse_broadcaster);
    return check_direct_errors();
}
