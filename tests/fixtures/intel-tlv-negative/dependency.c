// SPDX-License-Identifier: GPL-3.0-or-later
extern long write(int fd, const void* bytes, unsigned long size);

__attribute__((constructor)) static void initialize(void)
{
    (void)write(1, "dependency\n", 11);
}
