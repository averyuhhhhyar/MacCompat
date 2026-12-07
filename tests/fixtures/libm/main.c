// SPDX-License-Identifier: GPL-3.0-or-later
// Calls each libm and compiler-rt function that the Intel Swift runtime imports
// from libSystem. Built with -fno-builtin so every call reaches its import.

typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef __int128 i128;
typedef unsigned __int128 u128;

extern long double ceill(long double);
extern long double floorl(long double);
extern long double truncl(long double);
extern long double roundl(long double);
extern long double rintl(long double);
extern long double nearbyintl(long double);
extern double fma(double, double, double);
extern float fmaf(float, float, float);
extern long double fmal(long double, long double, long double);
extern double fmod(double, double);
extern float fmodf(float, float);
extern long double fmodl(long double, long double);
extern double remainder(double, double);
extern float remainderf(float, float);
extern long double remainderl(long double, long double);
extern double cos(double);
extern float cosf(float);
extern long double cosl(long double);
extern double sin(double);
extern float sinf(float);
extern long double sinl(long double);
extern double exp(double);
extern float expf(float);
extern long double expl(long double);
extern double exp2(double);
extern float exp2f(float);
extern long double exp2l(long double);
extern double log(double);
extern float logf(float);
extern long double logl(long double);
extern double log10(double);
extern float log10f(float);
extern long double log10l(long double);
extern double log2(double);
extern float log2f(float);
extern long double log2l(long double);
extern i128 __divti3(i128, i128);
extern i128 __modti3(i128, i128);
extern u128 __udivti3(u128, u128);
extern u128 __umodti3(u128, u128);
// compiler-rt on x86_64 Darwin returns the binary16 encoding as an integer.
extern u16 __truncsfhf2(float);
// Darwin callers may rely on a result narrower than int being promoted in EAX.
extern u32 promoted_truncsfhf2(float) __asm__("___truncsfhf2");
extern int* __error(void);
extern long write(int, const void*, unsigned long);

enum
{
    invalid = 1U << 0,
    divide_by_zero = 1U << 2,
    overflow = 1U << 3,
    inexact = 1U << 5,
    exception_flags = 0x3fU,
    to_nearest = 0,
    downward = 1,
    upward = 2,
    toward_zero = 3,
    guest_errno_sentinel = 42
};

#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            return fail(__LINE__);                                                                 \
        }                                                                                          \
    } while (0)

static int fail(unsigned line)
{
    static const char prefix[] = "libm fixture: check failed at main.c:";
    char digits[12];
    unsigned length = 0;
    digits[sizeof(digits) - ++length] = '\n';
    do
    {
        digits[sizeof(digits) - ++length] = (char)('0' + line % 10);
        line /= 10;
    } while (line != 0);
    write(2, prefix, sizeof(prefix) - 1);
    write(2, digits + sizeof(digits) - length, length);
    return 1;
}

// Darwin's fetestexcept reports the union of the x87 and SSE flags; which unit
// a libm function computes in is not part of its contract.
static unsigned raised(void)
{
    u16 status;
    __asm__ volatile("fnstsw %0" : "=m"(status));
    return (status | __builtin_ia32_stmxcsr()) & exception_flags;
}

static void clear_raised(void)
{
    __asm__ volatile("fnclex");
    __builtin_ia32_ldmxcsr(__builtin_ia32_stmxcsr() & ~exception_flags);
}

static void set_rounding(unsigned mode)
{
    u16 control;
    __asm__ volatile("fnstcw %0" : "=m"(control));
    control = (u16)((control & ~0x0c00U) | (mode << 10));
    __asm__ volatile("fldcw %0" : : "m"(control));
    __builtin_ia32_ldmxcsr((__builtin_ia32_stmxcsr() & ~0x6000U) | (mode << 13));
}

static int rounding_is(unsigned mode)
{
    u16 control;
    __asm__ volatile("fnstcw %0" : "=m"(control));
    return ((control >> 10) & 3U) == mode && ((__builtin_ia32_stmxcsr() >> 13) & 3U) == mode;
}

static int same32(float actual, float expected)
{
    const union
    {
        float value;
        u32 bits;
    } a = {actual}, e = {expected};
    return a.bits == e.bits;
}

static int same64(double actual, double expected)
{
    const union
    {
        double value;
        u64 bits;
    } a = {actual}, e = {expected};
    return a.bits == e.bits;
}

static int same80(long double actual, long double expected)
{
    const union
    {
        long double value;
        struct
        {
            u64 significand;
            u16 sign_and_exponent;
        } parts;
    } a = {actual}, e = {expected};
    return a.parts.significand == e.parts.significand &&
           a.parts.sign_and_exponent == e.parts.sign_and_exponent;
}

static int is_nan(long double value)
{
    return value != value;
}

static int near(long double actual, long double expected, long double relative)
{
    long double difference = actual - expected;
    if (difference < 0)
    {
        difference = -difference;
    }
    return difference <= (expected < 0 ? -expected : expected) * relative;
}

static float float_from_bits(u32 bits)
{
    const union
    {
        u32 bits;
        float value;
    } input = {bits};
    return input.value;
}

static i128 wide(u64 high, u64 low)
{
    return (i128)(((u128)high << 64) | low);
}

static int guest_errno_is_untouched(void)
{
    return *__error() == guest_errno_sentinel;
}

static int check_integral_rounding(void)
{
    const long double infinity = __builtin_infl();
    const long double nan = __builtin_nanl("");
    // 2^62 + 0.5 needs all 64 significand bits.
    const long double half_above = 0x1.0000000000000002p+62L;
    const long double next_integer = 0x1.0000000000000004p+62L;

    CHECK(same80(ceill(1.5L), 2.0L) && same80(ceill(-1.5L), -1.0L));
    CHECK(same80(ceill(-0.5L), -0.0L) && same80(ceill(0.0L), 0.0L) && same80(ceill(-0.0L), -0.0L));
    CHECK(same80(ceill(infinity), infinity) && same80(ceill(-infinity), -infinity));
    CHECK(is_nan(ceill(nan)) && same80(ceill(half_above), next_integer));

    CHECK(same80(floorl(1.5L), 1.0L) && same80(floorl(-1.5L), -2.0L));
    CHECK(same80(floorl(0.5L), 0.0L) && same80(floorl(0.0L), 0.0L) && same80(floorl(-0.0L), -0.0L));
    CHECK(same80(floorl(infinity), infinity) && same80(floorl(-infinity), -infinity));
    CHECK(is_nan(floorl(nan)) && same80(floorl(half_above), 0x1p+62L));

    CHECK(same80(truncl(1.75L), 1.0L) && same80(truncl(-1.75L), -1.0L));
    CHECK(same80(truncl(0.5L), 0.0L) && same80(truncl(-0.5L), -0.0L) &&
          same80(truncl(-0.0L), -0.0L));
    CHECK(same80(truncl(infinity), infinity) && same80(truncl(-infinity), -infinity));
    CHECK(is_nan(truncl(nan)) && same80(truncl(-half_above), -0x1p+62L));

    CHECK(same80(roundl(2.5L), 3.0L) && same80(roundl(-2.5L), -3.0L) &&
          same80(roundl(2.25L), 2.0L));
    CHECK(same80(roundl(0.5L), 1.0L) && same80(roundl(-0.25L), -0.0L) &&
          same80(roundl(0.0L), 0.0L));
    CHECK(same80(roundl(infinity), infinity) && same80(roundl(-infinity), -infinity));
    CHECK(is_nan(roundl(nan)) && same80(roundl(half_above), next_integer));

    CHECK(same80(rintl(2.5L), 2.0L) && same80(rintl(3.5L), 4.0L) && same80(rintl(-2.5L), -2.0L));
    CHECK(same80(rintl(-0.5L), -0.0L) && same80(rintl(0.0L), 0.0L) && same80(rintl(-0.0L), -0.0L));
    CHECK(same80(rintl(infinity), infinity) && same80(rintl(-infinity), -infinity));
    CHECK(is_nan(rintl(nan)) && same80(rintl(half_above), 0x1p+62L));

    CHECK(same80(nearbyintl(2.5L), 2.0L) && same80(nearbyintl(-3.5L), -4.0L));
    CHECK(same80(nearbyintl(0.5L), 0.0L) && same80(nearbyintl(-0.5L), -0.0L));
    CHECK(same80(nearbyintl(infinity), infinity) && same80(nearbyintl(-infinity), -infinity));
    CHECK(is_nan(nearbyintl(nan)) && same80(nearbyintl(half_above), 0x1p+62L));

    set_rounding(upward);
    CHECK(same80(rintl(2.5L), 3.0L) && same80(rintl(-2.5L), -2.0L));
    CHECK(same80(nearbyintl(2.25L), 3.0L) && same80(nearbyintl(-0.5L), -0.0L));
    CHECK(same80(floorl(1.5L), 1.0L) && same80(truncl(-1.5L), -1.0L) &&
          same80(roundl(-2.5L), -3.0L));
    CHECK(rounding_is(upward));
    set_rounding(downward);
    CHECK(same80(rintl(2.5L), 2.0L) && same80(rintl(-2.5L), -3.0L));
    CHECK(same80(nearbyintl(2.75L), 2.0L) && same80(nearbyintl(0.5L), 0.0L));
    CHECK(same80(ceill(1.5L), 2.0L) && same80(truncl(1.5L), 1.0L) && same80(roundl(2.5L), 3.0L));
    CHECK(rounding_is(downward));
    set_rounding(toward_zero);
    CHECK(same80(rintl(2.75L), 2.0L) && same80(rintl(-2.75L), -2.0L));
    CHECK(same80(nearbyintl(2.75L), 2.0L) && same80(nearbyintl(-2.75L), -2.0L));
    CHECK(same80(ceill(1.5L), 2.0L) && same80(floorl(-1.5L), -2.0L) && same80(roundl(2.5L), 3.0L));
    CHECK(rounding_is(toward_zero));
    set_rounding(to_nearest);

    clear_raised();
    const long double rounded = rintl(2.5L);
    const unsigned rint_flags = raised();
    clear_raised();
    const long double exact = rintl(2.0L);
    const unsigned exact_flags = raised();
    clear_raised();
    const long double quiet = nearbyintl(2.5L);
    const unsigned nearbyint_flags = raised();
    CHECK(same80(rounded, 2.0L) && rint_flags == inexact);
    CHECK(same80(exact, 2.0L) && exact_flags == 0);
    CHECK(same80(quiet, 2.0L) && nearbyint_flags == 0);
    CHECK(guest_errno_is_untouched());
    return 0;
}

static int check_fused_multiply_add(void)
{
    // (1 + e)(1 - e) - 1 is -e^2, which a rounded product loses.
    CHECK(same64(fma(0x1.0000000000001p+0, 0x1.ffffffffffffep-1, -1.0), -0x1p-104));
    CHECK(same32(fmaf(0x1.000002p+0f, 0x1.fffffcp-1f, -1.0f), -0x1p-46f));
    CHECK(same80(fmal(0x1.0000000000000002p+0L, 0x1.fffffffffffffffcp-1L, -1.0L), -0x1p-126L));
    // The exact product exceeds the format; the sum does not.
    CHECK(same64(fma(0x1.fffffffffffffp+1023, 2.0, -0x1.fffffffffffffp+1023),
                 0x1.fffffffffffffp+1023));
    CHECK(same32(fmaf(0x1.fffffep+127f, 2.0f, -0x1.fffffep+127f), 0x1.fffffep+127f));
    CHECK(same80(fmal(0x1.fffffffffffffffep+16383L, 2.0L, -0x1.fffffffffffffffep+16383L),
                 0x1.fffffffffffffffep+16383L));
    CHECK(same64(fma(3.0, 5.0, 7.0), 22.0) && same32(fmaf(3.0f, 5.0f, 7.0f), 22.0f));
    CHECK(same80(fmal(3.0L, 5.0L, 7.0L), 22.0L));

    CHECK(same64(fma(1.0, -0.0, -0.0), -0.0) && same64(fma(-1.0, 0.0, 0.0), 0.0));
    CHECK(same32(fmaf(1.0f, -0.0f, -0.0f), -0.0f) && same32(fmaf(-1.0f, 0.0f, 0.0f), 0.0f));
    CHECK(same80(fmal(1.0L, -0.0L, -0.0L), -0.0L) && same80(fmal(-1.0L, 0.0L, 0.0L), 0.0L));
    CHECK(same64(fma(__builtin_inf(), 2.0, 1.0), __builtin_inf()));
    CHECK(same32(fmaf(-__builtin_inff(), 2.0f, 1.0f), -__builtin_inff()));
    CHECK(same80(fmal(2.0L, __builtin_infl(), 1.0L), __builtin_infl()));
    CHECK(is_nan(fma(__builtin_nan(""), 1.0, 1.0)) && is_nan(fma(1.0, 1.0, __builtin_nan(""))));
    CHECK(is_nan(fmaf(1.0f, __builtin_nanf(""), 1.0f)));
    CHECK(is_nan(fmal(1.0L, 1.0L, __builtin_nanl(""))));

    clear_raised();
    const double undefined = fma(__builtin_inf(), 0.0, 1.0);
    const unsigned undefined_flags = raised();
    clear_raised();
    const float undefined_single = fmaf(0.0f, __builtin_inff(), 1.0f);
    const unsigned undefined_single_flags = raised();
    clear_raised();
    const long double undefined_extended = fmal(__builtin_infl(), 1.0L, -__builtin_infl());
    const unsigned undefined_extended_flags = raised();
    clear_raised();
    const double huge = fma(0x1.fffffffffffffp+1023, 2.0, 0.0);
    const unsigned huge_flags = raised();
    clear_raised();
    CHECK(is_nan(undefined) && (undefined_flags & invalid));
    CHECK(is_nan(undefined_single) && (undefined_single_flags & invalid));
    CHECK(is_nan(undefined_extended) && (undefined_extended_flags & invalid));
    CHECK(same64(huge, __builtin_inf()) && (huge_flags & overflow));
    CHECK(guest_errno_is_untouched());
    return 0;
}

static int check_remainders(void)
{
    CHECK(same64(fmod(5.5, 2.0), 1.5) && same64(fmod(-5.5, 2.0), -1.5));
    CHECK(same64(fmod(5.5, -2.0), 1.5) && same64(fmod(-6.0, 2.0), -0.0));
    CHECK(same64(fmod(6.0, 2.0), 0.0) && same64(fmod(0x1p+1000, 3.0), 1.0));
    CHECK(same64(fmod(1.25, __builtin_inf()), 1.25) && same64(fmod(-0.0, 3.0), -0.0));
    CHECK(same32(fmodf(5.5f, 2.0f), 1.5f) && same32(fmodf(-5.5f, 2.0f), -1.5f));
    CHECK(same32(fmodf(-6.0f, 2.0f), -0.0f) && same32(fmodf(0x1p+100f, 3.0f), 1.0f));
    CHECK(same32(fmodf(1.25f, -__builtin_inff()), 1.25f));
    CHECK(same80(fmodl(5.5L, 2.0L), 1.5L) && same80(fmodl(-5.5L, 2.0L), -1.5L));
    CHECK(same80(fmodl(-6.0L, 2.0L), -0.0L) && same80(fmodl(0x1p+16000L, 3.0L), 1.0L));
    CHECK(same80(fmodl(1.25L, __builtin_infl()), 1.25L));
    CHECK(same80(fmodl(0x1.0000000000000002p+62L, 2.0L), 0.5L));
    CHECK(is_nan(fmod(__builtin_nan(""), 2.0)) && is_nan(fmod(2.0, __builtin_nan(""))));
    CHECK(is_nan(fmodf(__builtin_nanf(""), 2.0f)) && is_nan(fmodl(2.0L, __builtin_nanl(""))));

    // The quotient rounds to nearest, ties to even.
    CHECK(same64(remainder(5.0, 2.0), 1.0) && same64(remainder(7.0, 2.0), -1.0));
    CHECK(same64(remainder(-5.0, 2.0), -1.0) && same64(remainder(5.5, 2.0), -0.5));
    CHECK(same64(remainder(6.0, 2.0), 0.0) && same64(remainder(-6.0, 2.0), -0.0));
    CHECK(same64(remainder(0x1p+1000, 3.0), 1.0) && same64(remainder(0x1p+1001, 3.0), -1.0));
    CHECK(same64(remainder(1.25, __builtin_inf()), 1.25));
    CHECK(same32(remainderf(5.0f, 2.0f), 1.0f) && same32(remainderf(7.0f, 2.0f), -1.0f));
    CHECK(same32(remainderf(-6.0f, 2.0f), -0.0f) && same32(remainderf(0x1p+101f, 3.0f), -1.0f));
    CHECK(same32(remainderf(1.25f, __builtin_inff()), 1.25f));
    CHECK(same80(remainderl(5.0L, 2.0L), 1.0L) && same80(remainderl(7.0L, 2.0L), -1.0L));
    CHECK(same80(remainderl(-6.0L, 2.0L), -0.0L));
    CHECK(same80(remainderl(0x1p+16001L, 3.0L), -1.0L));
    CHECK(same80(remainderl(1.25L, -__builtin_infl()), 1.25L));
    CHECK(same80(remainderl(0x1.0000000000000002p+62L, 2.0L), 0.5L));
    CHECK(is_nan(remainder(__builtin_nan(""), 2.0)) &&
          is_nan(remainderf(2.0f, __builtin_nanf(""))));
    CHECK(is_nan(remainderl(__builtin_nanl(""), 2.0L)));

    clear_raised();
    const double zero_divisor = fmod(1.0, 0.0);
    const unsigned zero_divisor_flags = raised();
    clear_raised();
    const float infinite_dividend = fmodf(__builtin_inff(), 2.0f);
    const unsigned infinite_dividend_flags = raised();
    clear_raised();
    const long double extended_zero_divisor = fmodl(1.0L, 0.0L);
    const unsigned extended_zero_divisor_flags = raised();
    clear_raised();
    const double remainder_zero_divisor = remainder(1.0, 0.0);
    const unsigned remainder_zero_divisor_flags = raised();
    clear_raised();
    const float remainder_infinite = remainderf(-__builtin_inff(), 2.0f);
    const unsigned remainder_infinite_flags = raised();
    clear_raised();
    const long double extended_remainder = remainderl(__builtin_infl(), 2.0L);
    const unsigned extended_remainder_flags = raised();
    clear_raised();
    CHECK(is_nan(zero_divisor) && (zero_divisor_flags & invalid));
    CHECK(is_nan(infinite_dividend) && (infinite_dividend_flags & invalid));
    CHECK(is_nan(extended_zero_divisor) && (extended_zero_divisor_flags & invalid));
    CHECK(is_nan(remainder_zero_divisor) && (remainder_zero_divisor_flags & invalid));
    CHECK(is_nan(remainder_infinite) && (remainder_infinite_flags & invalid));
    CHECK(is_nan(extended_remainder) && (extended_remainder_flags & invalid));
    CHECK(guest_errno_is_untouched());
    return 0;
}

// Host and Darwin results may differ in the last places; these bounds are a few
// units in the last place of each format.
static const long double single_tolerance = 0x1p-21L;
static const long double double_tolerance = 0x1p-50L;
static const long double extended_tolerance = 0x1p-61L;

static int check_trigonometry(void)
{
    static const long double cos_1 = 0.540302305868139717400937L;
    static const long double cos_2_5 = -0.801143615546933714833503L;
    static const long double sin_1 = 0.841470984807896506652502L;
    static const long double sin_2_5 = 0.598472144103956494051855L;

    CHECK(near(cos(1.0), cos_1, double_tolerance) && near(cos(-2.5), cos_2_5, double_tolerance));
    CHECK(near(cosf(1.0f), cos_1, single_tolerance) &&
          near(cosf(-2.5f), cos_2_5, single_tolerance));
    CHECK(near(cosl(1.0L), cos_1, extended_tolerance));
    CHECK(near(cosl(-2.5L), cos_2_5, extended_tolerance));
    CHECK(near(sin(1.0), sin_1, double_tolerance) && near(sin(-2.5), -sin_2_5, double_tolerance));
    CHECK(near(sinf(1.0f), sin_1, single_tolerance) &&
          near(sinf(-2.5f), -sin_2_5, single_tolerance));
    CHECK(near(sinl(1.0L), sin_1, extended_tolerance));
    CHECK(near(sinl(-2.5L), -sin_2_5, extended_tolerance));

    CHECK(same64(cos(0.0), 1.0) && same64(cos(-0.0), 1.0));
    CHECK(same32(cosf(0.0f), 1.0f) && same80(cosl(-0.0L), 1.0L));
    CHECK(same64(sin(0.0), 0.0) && same64(sin(-0.0), -0.0));
    CHECK(same32(sinf(0.0f), 0.0f) && same32(sinf(-0.0f), -0.0f));
    CHECK(same80(sinl(0.0L), 0.0L) && same80(sinl(-0.0L), -0.0L));
    CHECK(is_nan(cos(__builtin_nan(""))) && is_nan(cosf(__builtin_nanf(""))));
    CHECK(is_nan(cosl(__builtin_nanl(""))) && is_nan(sin(__builtin_nan(""))));
    CHECK(is_nan(sinf(__builtin_nanf(""))) && is_nan(sinl(__builtin_nanl(""))));

    clear_raised();
    const double cos_infinity = cos(__builtin_inf());
    const unsigned cos_flags = raised();
    clear_raised();
    const float cosf_infinity = cosf(-__builtin_inff());
    const unsigned cosf_flags = raised();
    clear_raised();
    const long double cosl_infinity = cosl(__builtin_infl());
    const unsigned cosl_flags = raised();
    clear_raised();
    const double sin_infinity = sin(-__builtin_inf());
    const unsigned sin_flags = raised();
    clear_raised();
    const float sinf_infinity = sinf(__builtin_inff());
    const unsigned sinf_flags = raised();
    clear_raised();
    const long double sinl_infinity = sinl(__builtin_infl());
    const unsigned sinl_flags = raised();
    clear_raised();
    CHECK(is_nan(cos_infinity) && (cos_flags & invalid));
    CHECK(is_nan(cosf_infinity) && (cosf_flags & invalid));
    CHECK(is_nan(cosl_infinity) && (cosl_flags & invalid));
    CHECK(is_nan(sin_infinity) && (sin_flags & invalid));
    CHECK(is_nan(sinf_infinity) && (sinf_flags & invalid));
    CHECK(is_nan(sinl_infinity) && (sinl_flags & invalid));
    CHECK(guest_errno_is_untouched());
    return 0;
}

static int check_exponentials(void)
{
    static const long double e = 2.71828182845904523536029L;
    static const long double exp_minus_3_25 = 0.0387742078317220098868998L;
    static const long double sqrt_2 = 1.41421356237309504880169L;
    static const long double exp2_minus_1_5 = 0.353553390593273762200422L;

    CHECK(near(exp(1.0), e, double_tolerance));
    CHECK(near(exp(-3.25), exp_minus_3_25, double_tolerance));
    CHECK(near(expf(1.0f), e, single_tolerance));
    CHECK(near(expf(-3.25f), exp_minus_3_25, single_tolerance));
    CHECK(near(expl(1.0L), e, extended_tolerance));
    CHECK(near(expl(-3.25L), exp_minus_3_25, extended_tolerance));
    CHECK(near(exp2(0.5), sqrt_2, double_tolerance));
    CHECK(near(exp2(-1.5), exp2_minus_1_5, double_tolerance));
    CHECK(near(exp2(10.0), 1024.0L, double_tolerance));
    CHECK(near(exp2f(0.5f), sqrt_2, single_tolerance));
    CHECK(near(exp2f(-1.5f), exp2_minus_1_5, single_tolerance));
    CHECK(near(exp2f(10.0f), 1024.0L, single_tolerance));
    CHECK(near(exp2l(0.5L), sqrt_2, extended_tolerance));
    CHECK(near(exp2l(-1.5L), exp2_minus_1_5, extended_tolerance));
    CHECK(near(exp2l(10.0L), 1024.0L, extended_tolerance));

    CHECK(same64(exp(0.0), 1.0) && same64(exp(-0.0), 1.0));
    CHECK(same64(exp(-__builtin_inf()), 0.0) && same64(exp(__builtin_inf()), __builtin_inf()));
    CHECK(same32(expf(0.0f), 1.0f) && same32(expf(-__builtin_inff()), 0.0f));
    CHECK(same32(expf(__builtin_inff()), __builtin_inff()));
    CHECK(same80(expl(0.0L), 1.0L) && same80(expl(-__builtin_infl()), 0.0L));
    CHECK(same80(expl(__builtin_infl()), __builtin_infl()));
    CHECK(same64(exp2(0.0), 1.0) && same64(exp2(-0.0), 1.0));
    CHECK(same64(exp2(-__builtin_inf()), 0.0) && same64(exp2(__builtin_inf()), __builtin_inf()));
    CHECK(same32(exp2f(0.0f), 1.0f) && same32(exp2f(-__builtin_inff()), 0.0f));
    CHECK(same32(exp2f(__builtin_inff()), __builtin_inff()));
    CHECK(same80(exp2l(0.0L), 1.0L) && same80(exp2l(-__builtin_infl()), 0.0L));
    CHECK(same80(exp2l(__builtin_infl()), __builtin_infl()));
    CHECK(is_nan(exp(__builtin_nan(""))) && is_nan(expf(__builtin_nanf(""))));
    CHECK(is_nan(expl(__builtin_nanl(""))) && is_nan(exp2(__builtin_nan(""))));
    CHECK(is_nan(exp2f(__builtin_nanf(""))) && is_nan(exp2l(__builtin_nanl(""))));

    clear_raised();
    const double exp_huge = exp(1000.0);
    const unsigned exp_flags = raised();
    clear_raised();
    const float expf_huge = expf(100.0f);
    const unsigned expf_flags = raised();
    clear_raised();
    const long double expl_huge = expl(20000.0L);
    const unsigned expl_flags = raised();
    clear_raised();
    const double exp2_huge = exp2(2000.0);
    const unsigned exp2_flags = raised();
    clear_raised();
    const float exp2f_huge = exp2f(200.0f);
    const unsigned exp2f_flags = raised();
    clear_raised();
    const long double exp2l_huge = exp2l(20000.0L);
    const unsigned exp2l_flags = raised();
    clear_raised();
    CHECK(same64(exp_huge, __builtin_inf()) && (exp_flags & overflow));
    CHECK(same32(expf_huge, __builtin_inff()) && (expf_flags & overflow));
    CHECK(same80(expl_huge, __builtin_infl()) && (expl_flags & overflow));
    CHECK(same64(exp2_huge, __builtin_inf()) && (exp2_flags & overflow));
    CHECK(same32(exp2f_huge, __builtin_inff()) && (exp2f_flags & overflow));
    CHECK(same80(exp2l_huge, __builtin_infl()) && (exp2l_flags & overflow));
    CHECK(guest_errno_is_untouched());
    return 0;
}

static int check_logarithms(void)
{
    static const long double ln_2 = 0.693147180559945309417232L;
    static const long double ln_10 = 2.30258509299404568401799L;
    static const long double log10_2 = 0.301029995663981195213739L;
    static const long double log2_3 = 1.58496250072115618145374L;
    static const long double log2_10 = 3.32192809488736234787032L;

    CHECK(near(log(2.0), ln_2, double_tolerance) && near(log(10.0), ln_10, double_tolerance));
    CHECK(near(logf(2.0f), ln_2, single_tolerance) && near(logf(10.0f), ln_10, single_tolerance));
    CHECK(near(logl(2.0L), ln_2, extended_tolerance));
    CHECK(near(logl(10.0L), ln_10, extended_tolerance));
    CHECK(near(log10(2.0), log10_2, double_tolerance));
    CHECK(near(log10(0.5), -log10_2, double_tolerance) &&
          near(log10(1000.0), 3.0L, double_tolerance));
    CHECK(near(log10f(2.0f), log10_2, single_tolerance));
    CHECK(near(log10f(0.5f), -log10_2, single_tolerance));
    CHECK(near(log10f(1000.0f), 3.0L, single_tolerance));
    CHECK(near(log10l(2.0L), log10_2, extended_tolerance));
    CHECK(near(log10l(0.5L), -log10_2, extended_tolerance));
    CHECK(near(log10l(1000.0L), 3.0L, extended_tolerance));
    CHECK(near(log2(3.0), log2_3, double_tolerance) && near(log2(10.0), log2_10, double_tolerance));
    CHECK(near(log2(0.125), -3.0L, double_tolerance));
    CHECK(near(log2f(3.0f), log2_3, single_tolerance));
    CHECK(near(log2f(10.0f), log2_10, single_tolerance));
    CHECK(near(log2f(0.125f), -3.0L, single_tolerance));
    CHECK(near(log2l(3.0L), log2_3, extended_tolerance));
    CHECK(near(log2l(10.0L), log2_10, extended_tolerance));
    CHECK(near(log2l(0.125L), -3.0L, extended_tolerance));

    CHECK(same64(log(1.0), 0.0) && same64(log(__builtin_inf()), __builtin_inf()));
    CHECK(same32(logf(1.0f), 0.0f) && same32(logf(__builtin_inff()), __builtin_inff()));
    CHECK(same80(logl(1.0L), 0.0L) && same80(logl(__builtin_infl()), __builtin_infl()));
    CHECK(same64(log10(1.0), 0.0) && same64(log10(__builtin_inf()), __builtin_inf()));
    CHECK(same32(log10f(1.0f), 0.0f) && same32(log10f(__builtin_inff()), __builtin_inff()));
    CHECK(same80(log10l(1.0L), 0.0L) && same80(log10l(__builtin_infl()), __builtin_infl()));
    CHECK(same64(log2(1.0), 0.0) && same64(log2(__builtin_inf()), __builtin_inf()));
    CHECK(same32(log2f(1.0f), 0.0f) && same32(log2f(__builtin_inff()), __builtin_inff()));
    CHECK(same80(log2l(1.0L), 0.0L) && same80(log2l(__builtin_infl()), __builtin_infl()));
    CHECK(is_nan(log(__builtin_nan(""))) && is_nan(logf(__builtin_nanf(""))));
    CHECK(is_nan(logl(__builtin_nanl(""))) && is_nan(log10(__builtin_nan(""))));
    CHECK(is_nan(log10f(__builtin_nanf(""))) && is_nan(log10l(__builtin_nanl(""))));
    CHECK(is_nan(log2(__builtin_nan(""))) && is_nan(log2f(__builtin_nanf(""))));
    CHECK(is_nan(log2l(__builtin_nanl(""))));

#define CHECK_LOG_ERRORS(function, one, zero, infinity)                                            \
    do                                                                                             \
    {                                                                                              \
        clear_raised();                                                                            \
        const long double domain = function(-(one));                                               \
        const unsigned domain_flags = raised();                                                    \
        clear_raised();                                                                            \
        const long double pole = function(zero);                                                   \
        const unsigned pole_flags = raised();                                                      \
        clear_raised();                                                                            \
        const long double negative_pole = function(-(zero));                                       \
        clear_raised();                                                                            \
        CHECK(is_nan(domain) && (domain_flags & invalid));                                         \
        CHECK(pole == -(infinity) && (pole_flags & divide_by_zero));                               \
        CHECK(negative_pole == -(infinity));                                                       \
        CHECK(guest_errno_is_untouched());                                                         \
    } while (0)
    CHECK_LOG_ERRORS(log, 1.0, 0.0, __builtin_inf());
    CHECK_LOG_ERRORS(logf, 1.0f, 0.0f, __builtin_inff());
    CHECK_LOG_ERRORS(logl, 1.0L, 0.0L, __builtin_infl());
    CHECK_LOG_ERRORS(log10, 1.0, 0.0, __builtin_inf());
    CHECK_LOG_ERRORS(log10f, 1.0f, 0.0f, __builtin_inff());
    CHECK_LOG_ERRORS(log10l, 1.0L, 0.0L, __builtin_infl());
    CHECK_LOG_ERRORS(log2, 1.0, 0.0, __builtin_inf());
    CHECK_LOG_ERRORS(log2f, 1.0f, 0.0f, __builtin_inff());
    CHECK_LOG_ERRORS(log2l, 1.0L, 0.0L, __builtin_infl());
#undef CHECK_LOG_ERRORS
    return 0;
}

static int check_division(i128 dividend, i128 divisor, i128 quotient, i128 remainder)
{
    CHECK(__divti3(dividend, divisor) == quotient);
    CHECK(__modti3(dividend, divisor) == remainder);
    CHECK((i128)((u128)quotient * (u128)divisor + (u128)remainder) == dividend);
    return 0;
}

static int check_unsigned_division(u128 dividend, u128 divisor, u128 quotient, u128 remainder)
{
    CHECK(__udivti3(dividend, divisor) == quotient);
    CHECK(__umodti3(dividend, divisor) == remainder);
    CHECK(quotient * divisor + remainder == dividend && remainder < divisor);
    return 0;
}

static int check_integer_division(void)
{
    const i128 dividend = wide(0x0123456789abcdef, 0xfedcba9876543210);
    const i128 divisor = wide(1, 0x23456789);
    const i128 quotient = wide(0, 0x012345678983ac7b);
    const i128 remainder = wide(0, 0x555adcc99650673d);
    // Truncating division: the remainder takes the dividend's sign.
    CHECK(check_division(dividend, divisor, quotient, remainder) == 0);
    CHECK(check_division(-dividend, divisor, -quotient, -remainder) == 0);
    CHECK(check_division(dividend, -divisor, -quotient, remainder) == 0);
    CHECK(check_division(-dividend, -divisor, quotient, -remainder) == 0);

    const i128 narrow_divisor = wide(0, 0xfedcba987);
    const i128 wide_quotient = wide(0x0000000000124924, 0x924998d0f98faf4b);
    const i128 narrow_remainder = wide(0, 0x00000007915d3e83);
    CHECK(check_division(dividend, narrow_divisor, wide_quotient, narrow_remainder) == 0);
    CHECK(check_division(-dividend, narrow_divisor, -wide_quotient, -narrow_remainder) == 0);
    CHECK(check_division(-7, 2, -3, -1) == 0 && check_division(7, -2, -3, 1) == 0);
    CHECK(check_division(0, -5, 0, 0) == 0 && check_division(5, dividend, 0, 5) == 0);
    const i128 minimum = wide(0x8000000000000000, 0);
    CHECK(check_division(minimum, 2, wide(0xc000000000000000, 0), 0) == 0);
    CHECK(check_division(minimum, 3, wide(0xd555555555555555, 0x5555555555555556), -2) == 0);
    // The quotient 2^127 does not fit; compiler-rt's magnitude division wraps it.
    CHECK(check_division(minimum, -1, minimum, 0) == 0);

    const u128 maximum = ~(u128)0;
    const u128 fives = (u128)wide(0x5555555555555555, 0x5555555555555555);
    const u128 tenth = (u128)wide(0x1999999999999999, 0x9999999999999999);
    CHECK(check_unsigned_division(maximum, 3, fives, 0) == 0);
    CHECK(check_unsigned_division(maximum, 10, tenth, 5) == 0);
    CHECK(check_unsigned_division(maximum, (u128)wide(1, 1), 0xffffffffffffffff, 0) == 0);
    const u128 high_dividend = (u128)wide(0xfedcba9876543210, 0x0123456789abcdef);
    const u128 high_divisor = (u128)wide(0x8000000000000000, 1);
    const u128 high_remainder = (u128)wide(0x7edcba9876543210, 0x0123456789abcdee);
    CHECK(check_unsigned_division(high_dividend, high_divisor, 1, high_remainder) == 0);
    CHECK(check_unsigned_division(high_dividend, 0xffffffff00000001, 0xfedcba997530eca8,
                                  0x77777776147ae147) == 0);
    CHECK(check_unsigned_division(5, maximum, 0, 5) == 0);
    CHECK(guest_errno_is_untouched());
    return 0;
}

static u16 compiler_conversion(float value)
{
    // Clang lowers this narrowing to a ___truncsfhf2 call and reads AX.
    volatile __fp16 half = value;
    const volatile unsigned char* const bytes = (const volatile unsigned char*)&half;
    const unsigned low = bytes[0];
    const unsigned high = bytes[1];
    return (u16)(low | (high << 8));
}

static int check_half(u32 single_bits, u16 half_bits)
{
    const float value = float_from_bits(single_bits);
    CHECK(__truncsfhf2(value) == half_bits);
    CHECK(promoted_truncsfhf2(value) == half_bits);
    CHECK(compiler_conversion(value) == half_bits);
    return 0;
}

static int check_half_conversion(void)
{
    CHECK(check_half(0x00000000, 0x0000) == 0 && check_half(0x80000000, 0x8000) == 0);
    CHECK(check_half(0x3f800000, 0x3c00) == 0 && check_half(0xc0000000, 0xc000) == 0);
    CHECK(check_half(0x7f800000, 0x7c00) == 0 && check_half(0xff800000, 0xfc00) == 0);
    // 1 + 2^-11 and 1 + 3 * 2^-11 are ties; each goes to the even neighbour.
    CHECK(check_half(0x3f801000, 0x3c00) == 0 && check_half(0x3f803000, 0x3c02) == 0);
    CHECK(check_half(0x3f801001, 0x3c01) == 0 && check_half(0x3f800fff, 0x3c00) == 0);
    CHECK(check_half(0xbf802fff, 0xbc01) == 0 && check_half(0x40490fdb, 0x4248) == 0);
    // 65504 is the largest binary16 value; the tie at 65520 goes to infinity.
    CHECK(check_half(0x477fe000, 0x7bff) == 0 && check_half(0x477fefff, 0x7bff) == 0);
    CHECK(check_half(0x477ff000, 0x7c00) == 0 && check_half(0xc77ff000, 0xfc00) == 0);
    CHECK(check_half(0x47800000, 0x7c00) == 0 && check_half(0x501502f9, 0x7c00) == 0);
    CHECK(check_half(0x7f7fffff, 0x7c00) == 0 && check_half(0xff7fffff, 0xfc00) == 0);
    // Subnormal results count multiples of 2^-24.
    CHECK(check_half(0x38800000, 0x0400) == 0 && check_half(0x38000000, 0x0200) == 0);
    CHECK(check_half(0x387fc000, 0x03ff) == 0 && check_half(0x387fe000, 0x0400) == 0);
    CHECK(check_half(0x33800000, 0x0001) == 0 && check_half(0xb3800000, 0x8001) == 0);
    CHECK(check_half(0x33c00000, 0x0002) == 0 && check_half(0x34200000, 0x0002) == 0);
    CHECK(check_half(0x33000000, 0x0000) == 0 && check_half(0x33000001, 0x0001) == 0);
    CHECK(check_half(0xb3000000, 0x8000) == 0 && check_half(0x00000001, 0x0000) == 0);
    CHECK(check_half(0x807fffff, 0x8000) == 0 && check_half(0x00800000, 0x0000) == 0);
    // NaNs come back quiet with the sign and the top payload bits.
    CHECK(check_half(0x7fc00000, 0x7e00) == 0 && check_half(0x7f800001, 0x7e00) == 0);
    CHECK(check_half(0xffc12000, 0xfe09) == 0 && check_half(0x7fa00000, 0x7f00) == 0);

    // The conversion is integer-only: it ignores the rounding mode and raises nothing.
    set_rounding(upward);
    clear_raised();
    const u16 rounded = __truncsfhf2(float_from_bits(0x3f800fff));
    const u16 saturated = __truncsfhf2(float_from_bits(0x501502f9));
    const u16 tiny = __truncsfhf2(float_from_bits(0x00000001));
    const u16 signaling = __truncsfhf2(float_from_bits(0x7f800001));
    const unsigned flags = raised();
    const int kept_rounding = rounding_is(upward);
    set_rounding(to_nearest);
    CHECK(rounded == 0x3c00 && saturated == 0x7c00 && tiny == 0x0000 && signaling == 0x7e00);
    CHECK(flags == 0 && kept_rounding);
    CHECK(guest_errno_is_untouched());
    return 0;
}

int main(void)
{
    *__error() = guest_errno_sentinel;
    return check_integral_rounding() || check_fused_multiply_add() || check_remainders() ||
           check_trigonometry() || check_exponentials() || check_logarithms() ||
           check_integer_division() || check_half_conversion();
}
