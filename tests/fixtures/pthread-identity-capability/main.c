// SPDX-License-Identifier: GPL-3.0-or-later
extern long write(int, const void*, unsigned long);
extern void* pthread_self(void);
extern unsigned pthread_mach_thread_np(void*);
extern void* pthread_from_mach_thread_np(unsigned);
extern int pthread_key_create(unsigned long*, void (*)(void*));
extern int pthread_setspecific(unsigned long, const void*);
extern void* pthread_getspecific(unsigned long);
extern int pthread_key_delete(unsigned long);

__attribute__((constructor)) static void mark_initializer(void)
{
    write(2, "fixture init\n", 13);
}

int main(void)
{
    write(2, "fixture entry\n", 14);
#if IDENTITY_CASE == 1
    return !pthread_self();
#elif IDENTITY_CASE == 2
    return pthread_mach_thread_np(0) != 0;
#elif IDENTITY_CASE == 3
    return pthread_from_mach_thread_np(0) != 0;
#else
    unsigned long key;
    return pthread_key_create(&key, 0) || pthread_setspecific(key, &key) ||
           pthread_getspecific(key) != &key || pthread_key_delete(key);
#endif
}
