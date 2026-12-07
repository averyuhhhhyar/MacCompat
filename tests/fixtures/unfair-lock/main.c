// SPDX-License-Identifier: GPL-3.0-or-later
typedef unsigned int Name;
typedef struct
{
    unsigned int word;
} Lock;
_Static_assert(sizeof(Lock) == 4 && _Alignof(Lock) == 4, "Intel Darwin os_unfair_lock");

extern void os_unfair_lock_lock(Lock*);
extern void os_unfair_lock_unlock(Lock*);
extern void lock_at_address(void*) __asm__("_os_unfair_lock_lock");
extern void* pthread_self(void);
extern Name pthread_mach_thread_np(void*);
extern void* pthread_from_mach_thread_np(Name);
extern int* __error(void);
extern int pthread_key_create(unsigned long*, void (*)(void*));
extern int pthread_setspecific(unsigned long, const void*);
extern int __cxa_atexit(void (*)(void*), void*, void*);
extern char __dso_handle;

extern void start_worker(int (*callback)(void));
extern void join_workers(void);
extern void finished_cleanup(void);
extern void increment_payload(void);
extern void observed_barge(void);

#define REQUIRE(check)                                                                             \
    do                                                                                             \
    {                                                                                              \
        if (!(check))                                                                              \
        {                                                                                          \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

static struct
{
    unsigned int before;
    Lock lock;
    unsigned int after;
} guarded = {0x01234567U, {0}, 0xfedcba98U};
static int payload;
static Name main_name, worker_name;
static _Atomic int stage;
static unsigned long key;

static unsigned int word(void)
{
    return __atomic_load_n(&guarded.lock.word, __ATOMIC_RELAXED);
}

static void wait_for_contention(Name owner)
{
    while (word() != (owner & ~1U))
    {
        __builtin_ia32_pause();
    }
}

static int consume(void)
{
    void* self = pthread_self();
    worker_name = pthread_mach_thread_np(self);
    REQUIRE((worker_name & 3U) == 3 && worker_name != main_name);
    void* main_thread = pthread_from_mach_thread_np(main_name);
    REQUIRE(main_thread && main_thread != self && pthread_mach_thread_np(main_thread) == main_name);
    *__error() = 51;
    os_unfair_lock_lock(&guarded.lock);
    REQUIRE(word() == worker_name && payload == 71 && *__error() == 51);
    stage = 1;
    while (stage != 2)
    {
        __builtin_ia32_pause();
    }
    payload = 72;
    os_unfair_lock_unlock(&guarded.lock);
    REQUIRE(*__error() == 51);
    return 0;
}

static int increment(void)
{
    const Name self = pthread_mach_thread_np(pthread_self());
    for (int i = 0; i < 200; ++i)
    {
        os_unfair_lock_lock(&guarded.lock);
        REQUIRE((word() | 1U) == self);
        ++payload;
        increment_payload();
        os_unfair_lock_unlock(&guarded.lock);
    }
    return 0;
}

static int check_contention(void)
{
    *__error() = 49;
    start_worker(consume);
    wait_for_contention(main_name);
    REQUIRE((word() | 1U) == pthread_mach_thread_np(pthread_self()));
    payload = 71;
    os_unfair_lock_unlock(&guarded.lock);
    while (stage != 1)
    {
        __builtin_ia32_pause();
    }
    REQUIRE(word() == worker_name);
    void* owner = pthread_from_mach_thread_np(word());
    REQUIRE(owner && owner != pthread_self() && pthread_mach_thread_np(owner) == worker_name);
    stage = 2;
    join_workers();
    REQUIRE(word() == 0 && payload == 72 && pthread_from_mach_thread_np(worker_name) == 0);
    REQUIRE(*__error() == 49);

    payload = 0;
    os_unfair_lock_lock(&guarded.lock);
    start_worker(increment);
    start_worker(increment);
    wait_for_contention(main_name);
    os_unfair_lock_unlock(&guarded.lock);
    os_unfair_lock_lock(&guarded.lock);
    if (payload == 0)
    {
        observed_barge();
        wait_for_contention(main_name);
    }
    os_unfair_lock_unlock(&guarded.lock);
    REQUIRE(increment() == 0);
    join_workers();
    REQUIRE(payload == 600 && word() == 0);
    REQUIRE(guarded.before == 0x01234567U && guarded.after == 0xfedcba98U);
    return 0;
}

static void destroy(void* address)
{
    os_unfair_lock_lock(address);
    if (word() == pthread_mach_thread_np(pthread_self()) && payload == 19)
    {
        os_unfair_lock_unlock(address);
        finished_cleanup();
    }
}

static int set_key(void)
{
    return pthread_setspecific(key, &guarded.lock);
}

static void release_at_close(void* address)
{
    payload = 19;
    os_unfair_lock_unlock(address);
}

static int unlock_as_peer(void)
{
    os_unfair_lock_unlock(&guarded.lock);
    return __LINE__;
}

static int abandon(void)
{
    os_unfair_lock_lock(&guarded.lock);
    const Name owner = pthread_mach_thread_np(pthread_self());
    stage = 1;
    wait_for_contention(owner);
    return 0;
}

int main(int argc, char** argv)
{
    REQUIRE(argc == 2 && word() == 0);
    main_name = pthread_mach_thread_np(pthread_self());
    REQUIRE((main_name & 3U) == 3U);
    switch (argv[1][0])
    {
    case 'e':
        os_unfair_lock_unlock(&guarded.lock);
        return __LINE__;
    case 'z':
        os_unfair_lock_lock(0);
        return __LINE__;
    case 'm':
        lock_at_address((unsigned char*)&guarded.lock + 1);
        return __LINE__;
    case 'b':
        guarded.lock.word = 5;
        os_unfair_lock_lock(&guarded.lock);
        return __LINE__;
    case 'a':
        start_worker(abandon);
        while (stage == 0)
        {
            __builtin_ia32_pause();
        }
        os_unfair_lock_lock(&guarded.lock);
        return __LINE__;
    }
    os_unfair_lock_lock(&guarded.lock);
    REQUIRE(word() == main_name);
    switch (argv[1][0])
    {
    case 'n':
        return check_contention();
    case 'c':
        REQUIRE(pthread_key_create(&key, destroy) == 0);
        REQUIRE(__cxa_atexit(release_at_close, &guarded.lock, &__dso_handle) == 0);
        start_worker(set_key);
        wait_for_contention(main_name);
        return 0;
    case 'r':
        os_unfair_lock_lock(&guarded.lock);
        return __LINE__;
    case 'p':
        start_worker(unlock_as_peer);
        join_workers();
        return __LINE__;
    default:
        return __LINE__;
    }
}
