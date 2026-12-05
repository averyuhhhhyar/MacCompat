// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct
{
    double x, y;
} NSPoint;

typedef struct
{
    double width, height;
} NSSize;

typedef struct
{
    NSPoint origin;
    NSSize size;
} NSRect;

_Static_assert(sizeof(NSRect) == 32 && _Alignof(NSRect) == 8, "Intel NSRect layout");
_Static_assert(__builtin_offsetof(NSRect, size.height) == 24, "Intel NSRect field offset");

extern const NSRect NSZeroRect;
// This initialized pointer produces a data bind with an addend, separately from the GOT.
static const double* volatile height = &NSZeroRect.size.height;

static int is_positive_zero(double value)
{
    return value == 0.0 && !__builtin_signbit(value);
}

int main(void)
{
    const volatile NSRect* const rect = &NSZeroRect;
    const volatile double* const bound_height = height;
    if (bound_height != &rect->size.height)
    {
        return 1;
    }
    return is_positive_zero(rect->origin.x) && is_positive_zero(rect->origin.y) &&
                   is_positive_zero(rect->size.width) && is_positive_zero(*bound_height)
               ? 0
               : 2;
}
