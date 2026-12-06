// SPDX-License-Identifier: GPL-3.0-or-later

extern double guest_pow(double base, double exponent) __asm__("_pow");
extern int __fpclassifyd(double value);
extern int* __error(void);

static int check_classification(void)
{
    const struct
    {
        unsigned long long bits;
        int category;
    } cases[] = {
        {0x7ff8000000000000ULL, 1}, // Quiet NaN.
        {0x7ff0000000000001ULL, 1}, // Signaling NaN.
        {0x7ff0000000000000ULL, 2}, {0xfff0000000000000ULL, 2},
        {0x0000000000000000ULL, 3}, {0x8000000000000000ULL, 3},
        {0x0010000000000000ULL, 4}, // Smallest normal.
        {0xbff0000000000000ULL, 4}, {0x8000000000000001ULL, 5},
        {0x000fffffffffffffULL, 5}, // Largest subnormal.
    };
    const unsigned original = __builtin_ia32_stmxcsr();
    const unsigned clear_exceptions = original & ~0x3fU;
    __builtin_ia32_ldmxcsr(clear_exceptions);
    int passed = 1;
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        const union
        {
            unsigned long long bits;
            double value;
        } input = {cases[i].bits};
        if (__fpclassifyd(input.value) != cases[i].category)
        {
            passed = 0;
            break;
        }
    }
    passed = passed && __builtin_ia32_stmxcsr() == clear_exceptions;
    __builtin_ia32_ldmxcsr(original);
    return passed;
}

int main(void)
{
    enum
    {
        invalid = 1U << 0,
        divide_by_zero = 1U << 2,
        exception_flags = 0x3fU
    };

    int* const guest_errno = __error();
    *guest_errno = 42;
    const unsigned original = __builtin_ia32_stmxcsr();
    __builtin_ia32_ldmxcsr(original & ~exception_flags);

    const double digit_weight = guest_pow(0.1, 3);
    const double domain = guest_pow(-2, 0.5);
    const unsigned domain_flags = __builtin_ia32_stmxcsr();
    const double pole = guest_pow(-0.0, -3);
    const unsigned pole_flags = __builtin_ia32_stmxcsr();
    __builtin_ia32_ldmxcsr(original);

    if (!(digit_weight >= 0.000999999999999 && digit_weight <= 0.001000000000001))
    {
        return 1;
    }
    if (!__builtin_isnan(domain) || !(domain_flags & invalid))
    {
        return 2;
    }
    if (pole != -__builtin_inf() ||
        (pole_flags & (invalid | divide_by_zero)) != (invalid | divide_by_zero))
    {
        return 3;
    }
    if (*guest_errno != 42)
    {
        return 4;
    }
    return check_classification() ? 0 : 5;
}
