// SPDX-License-Identifier: GPL-3.0-or-later
extern long write(int, const void*, unsigned long);
extern int umbrella_state;
extern int overlay_state;

int main(void)
{
    if (umbrella_state != 3 || overlay_state != 2)
    {
        return 1;
    }
    write(1, "main\n", 5);
    return 73;
}
