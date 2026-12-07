// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>

extern void memset_pattern16(void*, const void*, size_t);
extern void* memset(void*, int, size_t);

// The driver supplies the ends of a writable page and a read-only pattern page.
unsigned char* page_ends[2];

static int check_fill(size_t length, size_t slack)
{
    unsigned char* const dst = page_ends[0] - slack - length;
    const unsigned char* const pattern = page_ends[1] - slack - 16;
    memset(dst - 1, 0xaa, length + slack + 1);
    memset_pattern16(dst, pattern, length);
    if (dst[-1] != 0xaa || (slack && dst[length] != 0xaa))
    {
        return 1;
    }
    for (size_t i = 0; i < length; ++i)
    {
        if (dst[i] != pattern[i % 16])
        {
            return 2;
        }
    }
    return 0;
}

int main(void)
{
    for (size_t slack = 0; slack <= 1; ++slack)
    {
        for (size_t n = 0; n <= 33; ++n)
        {
            if (check_fill(n, slack))
            {
                return 1;
            }
        }
        if (check_fill(128, slack) || check_fill(228, slack) || check_fill(1536, slack))
        {
            return 2;
        }
    }
    return 0;
}
