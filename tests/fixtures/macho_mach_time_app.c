// SPDX-License-Identifier: GPL-3.0-or-later

struct mach_timebase_info
{
    unsigned int numer;
    unsigned int denom;
};

extern unsigned long long mach_absolute_time(void);
extern int mach_timebase_info(struct mach_timebase_info* info);
extern int* __error(void);

int main(void)
{
    struct
    {
        unsigned int before;
        struct mach_timebase_info info;
        unsigned int after;
    } slot = {0x12345678U, {0, 0}, 0x9ABCDEF0U};

    int* const error = __error();
    *error = 123;
    if (mach_timebase_info(0) != 4 || *error != 123)
    {
        return 1;
    }

    struct mach_timebase_info second = {2, 3};
    if (mach_timebase_info(&slot.info) != 0 || mach_timebase_info(&second) != 0 ||
        slot.info.numer != 1 || slot.info.denom != 1 || second.numer != 1 || second.denom != 1 ||
        slot.before != 0x12345678U || slot.after != 0x9ABCDEF0U)
    {
        return 2;
    }

    const unsigned long long first_ticks = mach_absolute_time();
    const unsigned long long second_ticks = mach_absolute_time();
    return first_ticks != 0 && second_ticks >= first_ticks && *error == 123 ? 0 : 3;
}
