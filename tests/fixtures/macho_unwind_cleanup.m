// SPDX-License-Identifier: GPL-3.0-or-later
void guest_cleanup(id object, volatile unsigned* count)
{
    @try
    {
        @throw object;
    }
    @finally
    {
        ++*count;
    }
}
