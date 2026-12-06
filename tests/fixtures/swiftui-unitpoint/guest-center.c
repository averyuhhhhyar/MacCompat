// SPDX-License-Identifier: GPL-3.0-or-later
// Research-only dylib; the guest checks the real caller's two return registers.
struct Point
{
    double x;
    double y;
};

struct Point center(void) __asm__("_$s7SwiftUI9UnitPointV6centerACvgZ") __attribute__((swiftcall));

struct Point center(void)
{
#if defined(WRONG_FIRST_COORDINATE)
    return (struct Point){0.25, 0.5};
#elif defined(WRONG_SECOND_COORDINATE)
    return (struct Point){0.5, 0.25};
#else
    return (struct Point){0.5, 0.5};
#endif
}
