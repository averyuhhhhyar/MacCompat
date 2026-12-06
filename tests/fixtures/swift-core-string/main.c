// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdint.h>

extern int32_t measureInteger(int32_t value);

int main(void)
{
    return measureInteger(-12345) == 6 ? 73 : 21;
}
