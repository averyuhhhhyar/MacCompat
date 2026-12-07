// SPDX-License-Identifier: GPL-3.0-or-later
extern long write(int, const void*, unsigned long);
extern int umbrella_state;

int overlay_state;

__attribute__((constructor)) static void start_overlay(void)
{
    overlay_state = umbrella_state == 1 && overlay_state == 0 ? 2 : -1;
    write(1, "overlay\n", 8);
}
