// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct darwin_pthread* pthread_t;
typedef unsigned int mach_port_t;
typedef unsigned long pthread_key_t;

extern pthread_t pthread_self(void);
extern mach_port_t pthread_mach_thread_np(pthread_t);
extern pthread_t pthread_from_mach_thread_np(mach_port_t);
extern int pthread_key_create(pthread_key_t*, void (*destructor)(void*));
extern int pthread_setspecific(pthread_key_t, const void*);
extern void* pthread_getspecific(pthread_key_t);
extern int pthread_key_delete(pthread_key_t);
extern void run_final_pass_worker(int (*observe)(void));

static pthread_t launcher;
static mach_port_t launcher_name;
static mach_port_t worker_name;

static int observe(void)
{
    pthread_t self = pthread_self();
    if (!self || self == launcher)
    {
        return __LINE__;
    }
    worker_name = pthread_mach_thread_np(self);
    if (!worker_name || worker_name == ~0U || worker_name == launcher_name ||
        pthread_from_mach_thread_np(worker_name) != self)
    {
        return __LINE__;
    }
    return pthread_from_mach_thread_np(launcher_name) == launcher ? 0 : __LINE__;
}

int main(void)
{
    launcher = pthread_self();
    launcher_name = pthread_mach_thread_np(launcher);
    if (!launcher || !launcher_name || pthread_from_mach_thread_np(launcher_name) != launcher)
    {
        return __LINE__;
    }
    // Identity alone need not arm native TSD. Allocate the runtime key before the driver key.
    pthread_key_t key;
    if (pthread_key_create(&key, 0) != 0 || pthread_setspecific(key, launcher) != 0)
    {
        return __LINE__;
    }
    run_final_pass_worker(observe);
    if (pthread_self() != launcher || pthread_from_mach_thread_np(launcher_name) != launcher)
    {
        return __LINE__;
    }
    if (!worker_name || pthread_from_mach_thread_np(worker_name) != 0)
    {
        return __LINE__;
    }
    if (pthread_getspecific(key) != launcher || pthread_key_delete(key) != 0)
    {
        return __LINE__;
    }
    return 0;
}
