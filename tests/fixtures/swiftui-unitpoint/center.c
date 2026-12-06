// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdio.h>

#if !defined(__x86_64__)
#error This probe checks the Intel two-register return convention.
#endif

struct Point
{
    double x;
    double y;
};

// Give C a label that does not start with the AT&T immediate prefix '$'.
#ifdef __APPLE__
__asm__(".set probe_center, _$s7SwiftUI9UnitPointV6centerACvgZ");
#else
__asm__(".set probe_center, $s7SwiftUI9UnitPointV6centerACvgZ");
#endif
extern struct Point center(void) __asm__("probe_center");

int main(void)
{
    const struct Point result = center();
    printf("UnitPoint.center: x=%.17g y=%.17g\n", result.x, result.y);
    return (result.x != 0.5) | ((result.y != 0.5) << 1);
}
