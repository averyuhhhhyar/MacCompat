// SPDX-License-Identifier: GPL-3.0-or-later

_Static_assert(sizeof(int) == 4, "Darwin pid_t must be 32-bit");

int (*maccompat_fixture_host_getpid)(void);

int getpid(void)
{
    return maccompat_fixture_host_getpid ? maccompat_fixture_host_getpid() : -1;
}
