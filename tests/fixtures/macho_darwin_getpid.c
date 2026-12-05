// SPDX-License-Identifier: GPL-3.0-or-later

_Static_assert(sizeof(int) == 4, "Darwin pid_t must be 32-bit");

int (*maccompat_fixture_host_getpid)(void);

// Lazy stubs name this entry, which has no leading underscore. The loader
// binds every lazy pointer before guest code runs.
void dyld_stub_binder(void) __asm__("dyld_stub_binder");
void dyld_stub_binder(void)
{
    __builtin_trap();
}

int getpid(void)
{
    return maccompat_fixture_host_getpid ? maccompat_fixture_host_getpid() : -1;
}
