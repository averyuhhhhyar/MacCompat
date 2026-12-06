// SPDX-License-Identifier: GPL-3.0-or-later

extern double guest_pow(double base, double exponent) __asm__("_pow");
extern int* __error(void);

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
    return *guest_errno == 42 ? 0 : 4;
}
