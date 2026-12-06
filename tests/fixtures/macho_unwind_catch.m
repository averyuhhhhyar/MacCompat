// SPDX-License-Identifier: GPL-3.0-or-later
extern void guest_cleanup(id object, volatile unsigned* count);

int guest_catch(id object, volatile unsigned* count)
{
    @try
    {
        guest_cleanup(object, count);
        return 2;
    }
    @catch (...)
    {
    }
    return *count == 1 ? 73 : 1;
}
