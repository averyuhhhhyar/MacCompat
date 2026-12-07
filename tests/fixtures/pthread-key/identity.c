// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct darwin_pthread* pthread_t;
typedef unsigned int mach_port_t;
typedef unsigned long pthread_key_t;
_Static_assert(sizeof(pthread_t) == 8 && sizeof(mach_port_t) == 4, "Intel Darwin LP64");

extern pthread_t pthread_self(void);
extern mach_port_t pthread_mach_thread_np(pthread_t);
extern pthread_t pthread_from_mach_thread_np(mach_port_t);
extern int pthread_key_create(pthread_key_t*, void (*destructor)(void*));
extern int pthread_setspecific(pthread_key_t, const void*);
extern void* pthread_getspecific(pthread_key_t);
extern int pthread_key_delete(pthread_key_t);
extern int* __error(void);
extern void run_workers(int (*prepare)(int), int (*while_parked)(void), int (*finish)(int));
extern int exiting_worker(void);

#define REQUIRE(check)                                                                             \
    do                                                                                             \
    {                                                                                              \
        if (!(check))                                                                              \
        {                                                                                          \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

enum
{
    worker_count = 2,
    main_index = worker_count,
    thread_count = worker_count + 1,
    darwin_einval = 22
};

struct identity
{
    pthread_t thread;
    mach_port_t name;
};

// Only these guest-observed names survive remapping the guest for a second launch.
extern mach_port_t previous_identity_names[thread_count];
static struct identity threads[thread_count];
static pthread_key_t key;
static int destructor_result[worker_count] = {-1, -1};
static _Atomic int invalid_worker_error;

static struct identity current_identity(void)
{
    pthread_t self = pthread_self();
    return (struct identity){self, pthread_mach_thread_np(self)};
}

static unsigned long signature_token(pthread_t thread)
{
    unsigned long signature;
    __builtin_memcpy(&signature, thread, sizeof(signature));
    return signature ^ (unsigned long)thread;
}

static int inspect(struct identity id)
{
    REQUIRE(id.thread != 0 && id.name != 0 && id.name != ~0U);
    REQUIRE((id.name & 3U) == 3U);
    REQUIRE(pthread_mach_thread_np(id.thread) == id.name);
    REQUIRE(pthread_from_mach_thread_np(id.name) == id.thread);

    // Darling libpthread a19a89d (Intel LP64): TSD at +224, self in slot 0, Mach name in slot 3.
    const unsigned char* tsd = (const unsigned char*)id.thread + 224;
    pthread_t cached_self;
    mach_port_t cached_name;
    __builtin_memcpy(&cached_self, tsd, sizeof(cached_self));
    __builtin_memcpy(&cached_name, tsd + 3 * sizeof(void*), sizeof(cached_name));
    REQUIRE(cached_self == id.thread && cached_name == id.name);
    REQUIRE(signature_token(id.thread) == signature_token(threads[main_index].thread));
    return 0;
}

static int prepare(int index)
{
    threads[index] = current_identity();
    // Worker 1 must retire its identity even though it never installs a key value.
    if (index == 0)
    {
        REQUIRE(pthread_setspecific(key, &threads[index]) == 0);
    }
    return inspect(threads[index]);
}

static int while_parked(void)
{
    REQUIRE(pthread_self() == threads[main_index].thread);
    // A returned Mach name is not a dynamic key. Rejecting it must preserve both namespaces.
    REQUIRE(threads[0].name > 0xffffU);
    int* const guest_errno = __error();
    *guest_errno = 87;
    REQUIRE(pthread_key_delete(threads[0].name) == darwin_einval);
    REQUIRE(*guest_errno == 87 && pthread_getspecific(key) == &threads[main_index]);
    // Both workers are parked: the registered dynamic value occupies its real Intel TSD slot.
    const void* value;
    const unsigned char* worker_tsd = (const unsigned char*)threads[0].thread + 224;
    __builtin_memcpy(&value, worker_tsd + key * sizeof(void*), sizeof(value));
    REQUIRE(value == &threads[0]);
    for (int i = 0; i < thread_count; ++i)
    {
        const int error = inspect(threads[i]);
        if (error != 0)
        {
            return error;
        }
        REQUIRE(pthread_from_mach_thread_np(previous_identity_names[i]) == 0);
        for (int j = 0; j < i; ++j)
        {
            REQUIRE(threads[i].thread != threads[j].thread);
            REQUIRE((threads[i].name & ~3U) != (threads[j].name & ~3U));
        }
        previous_identity_names[i] = threads[i].name;
    }
    return 0;
}

static int finish(int index)
{
    REQUIRE(pthread_self() == threads[index].thread);
    return inspect(threads[main_index]);
}

static void destroy(void* value)
{
    const int index = exiting_worker();
    if (index < 0 || index >= worker_count)
    {
        invalid_worker_error = __LINE__;
        return;
    }
    if (value != &threads[index] || destructor_result[index] != -1 ||
        pthread_self() != threads[index].thread)
    {
        destructor_result[index] = __LINE__;
        return;
    }
    destructor_result[index] = inspect(threads[index]);
}

int main(void)
{
    threads[main_index] = current_identity();
    REQUIRE(threads[main_index].thread != 0);

    // Probe only the public cleanup-stack slot, not cleanup-handler push/pop behavior.
    char marker;
    void* volatile* slot = (void* volatile*)((unsigned char*)threads[main_index].thread + 8);
    void* saved = *slot;
    *slot = &marker;
    void* observed = *slot;
    *slot = saved;
    REQUIRE(observed == &marker && *slot == saved);

    REQUIRE(pthread_mach_thread_np(0) == 0);
    REQUIRE(pthread_mach_thread_np((pthread_t)1UL) == 0);
    REQUIRE(pthread_from_mach_thread_np(0) == 0 && pthread_from_mach_thread_np(~0U) == 0);
    const mach_port_t unknown = threads[main_index].name == 0x123403U ? 0x123503U : 0x123403U;
    REQUIRE(pthread_from_mach_thread_np(unknown) == 0);
    REQUIRE(pthread_key_create(&key, destroy) == 0);
    REQUIRE(pthread_setspecific(key, &threads[main_index]) == 0);
    run_workers(prepare, while_parked, finish);
    if (invalid_worker_error != 0)
    {
        return invalid_worker_error;
    }
    REQUIRE(destructor_result[0] != -1 && destructor_result[1] == -1);
    if (destructor_result[0] != 0)
    {
        return destructor_result[0];
    }
    for (int i = 0; i < worker_count; ++i)
    {
        REQUIRE(pthread_from_mach_thread_np(threads[i].name) == 0);
    }
    REQUIRE(pthread_key_delete(key) == 0);
    REQUIRE(pthread_self() == threads[main_index].thread);
    return inspect(threads[main_index]);
}
