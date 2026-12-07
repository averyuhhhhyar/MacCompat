// SPDX-License-Identifier: GPL-3.0-or-later
typedef unsigned long pthread_key_t;
extern int pthread_key_create(pthread_key_t*, void (*destructor)(void*));
extern int pthread_setspecific(pthread_key_t, const void*);
extern int __cxa_atexit(void (*handler)(void*), void* argument, void* dso);
extern char __dso_handle;

extern void start_shutdown_worker(int (*install)(void*));
extern void await_exit_handler(void* worker, int number);
extern void signal_exit_handler(void* worker, int number);

static pthread_key_t key;

static void first_handler(void* worker)
{
    signal_exit_handler(worker, 1);
}

static void second_handler(void* worker)
{
    signal_exit_handler(worker, 2);
}

static void destroy(void* worker)
{
    await_exit_handler(worker, 1);
    if (__cxa_atexit(second_handler, worker, &__dso_handle) == 0)
    {
        await_exit_handler(worker, 2);
    }
}

static int install(void* worker)
{
    if (__cxa_atexit(first_handler, worker, &__dso_handle) != 0)
    {
        return __LINE__;
    }
    return pthread_setspecific(key, worker);
}

int main(void)
{
    if (pthread_key_create(&key, destroy) != 0)
    {
        return __LINE__;
    }
    start_shutdown_worker(install);
    return 0;
}
