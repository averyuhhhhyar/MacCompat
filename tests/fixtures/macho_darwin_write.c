// SPDX-License-Identifier: GPL-3.0-or-later

long (*maccompat_fixture_host_write)(int, const void*, unsigned long);
int* (*maccompat_fixture_host_error)(void);

long write(int descriptor, const void* bytes, unsigned long size)
{
    return maccompat_fixture_host_write(descriptor, bytes, size);
}

int* __error(void)
{
    return maccompat_fixture_host_error();
}
