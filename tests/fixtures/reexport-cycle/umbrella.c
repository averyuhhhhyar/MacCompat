// SPDX-License-Identifier: GPL-3.0-or-later
extern long write(int, const void*, unsigned long);
extern int overlay_state;

int umbrella_state = 1;

__attribute__((constructor)) static void start_umbrella(void)
{
    umbrella_state = umbrella_state == 1 && overlay_state == 2 ? 3 : -1;
    write(1, "umbrella\n", 9);
}
