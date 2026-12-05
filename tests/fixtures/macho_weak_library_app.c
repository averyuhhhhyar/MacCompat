// SPDX-License-Identifier: GPL-3.0-or-later
extern int launch_dep_order __attribute__((weak_import));
extern int getpid(void);

int main(void)
{
    if (getpid() <= 0)
    {
        return 1;
    }
    if (&launch_dep_order == 0)
    {
        return 0;
    }
    return launch_dep_order == 1 ? 27 : 2;
}
