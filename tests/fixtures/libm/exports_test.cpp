// SPDX-License-Identifier: GPL-3.0-or-later
// Calls the libSystem libm exports at the addresses a guest binds. A guest
// cannot observe the host errno, so the comparison with glibc happens here.
#include <logic_compat/runtime/launch.hpp>
#include <logic_compat/types.hpp>

#include <array>
#include <bit>
#include <cerrno>
#include <cfenv>
#include <cmath>
#include <concepts>
#include <cstring>
#include <limits>
#include <string_view>

#include <gtest/gtest.h>

namespace
{

template <typename Function> auto exported(std::string_view name) -> Function*
{
    for (const auto& image : logic_compat::runtime::host_images())
    {
        if (image.install_name != "/usr/lib/libSystem.B.dylib")
        {
            continue;
        }
        for (const auto& symbol : image.symbols)
        {
            if (symbol.name == name)
            {
                return reinterpret_cast<Function*>(symbol.address);
            }
        }
    }
    return nullptr;
}

template <std::floating_point Value> constexpr auto inputs() -> std::array<Value, 15>
{
    using Limits = std::numeric_limits<Value>;
    return {Value{0},           -Value{0},           Value{1},           -Value{1},
            Value{0.5},         Value{2.5},          -Value{2.5},        Value{1e4},
            Limits::max(),      -Limits::max(),      Limits::min(),      Limits::denorm_min(),
            Limits::infinity(), -Limits::infinity(), Limits::quiet_NaN()};
}

// x87 extended values occupy the low ten bytes of their storage.
template <std::floating_point Value>
constexpr usize value_bytes = sizeof(Value) == 16 ? 10 : sizeof(Value);

struct Outcome
{
    int error;
    int exceptions;
};

// The export must return the host function's bits and raise the same
// exceptions, with the host errno left as it was in both cases tried.
template <std::floating_point Value, std::same_as<Value>... Arguments>
void expect_forwarded(std::string_view name, Value (*host)(Arguments...), Arguments... arguments)
{
    auto* const guest = exported<Value(Arguments...)>(name);
    ASSERT_NE(guest, nullptr) << name;
    ASSERT_EQ(std::feclearexcept(FE_ALL_EXCEPT), 0);
    // A visible callee could be expanded inline as a builtin instead of calling glibc.
    Value (*volatile reference)(Arguments...) = host;
    const Value expected = reference(arguments...);
    const int expected_exceptions = std::fetestexcept(FE_ALL_EXCEPT);
    for (const int previous : {0, 77})
    {
        errno = previous;
        ASSERT_EQ(std::feclearexcept(FE_ALL_EXCEPT), 0);
        const Value actual = guest(arguments...);
        const Outcome outcome{errno, std::fetestexcept(FE_ALL_EXCEPT)};
        EXPECT_EQ(outcome.error, previous) << name;
        EXPECT_EQ(outcome.exceptions, expected_exceptions) << name;
        EXPECT_EQ(std::memcmp(&actual, &expected, value_bytes<Value>), 0) << name;
    }
}

template <std::floating_point Value> struct Unary
{
    std::string_view symbol;
    Value (*host)(Value);
};

template <std::floating_point Value> struct Binary
{
    std::string_view symbol;
    Value (*host)(Value, Value);
};

template <std::floating_point Value> struct Ternary
{
    std::string_view symbol;
    Value (*host)(Value, Value, Value);
};

template <std::floating_point Value, usize Count>
void expect_unary(const std::array<Unary<Value>, Count>& functions)
{
    for (const auto& [symbol, host] : functions)
    {
        for (const Value argument : inputs<Value>())
        {
            expect_forwarded(symbol, host, argument);
        }
    }
}

template <std::floating_point Value, usize Count>
void expect_binary(const std::array<Binary<Value>, Count>& functions)
{
    for (const auto& [symbol, host] : functions)
    {
        for (const Value first : inputs<Value>())
        {
            for (const Value second : inputs<Value>())
            {
                expect_forwarded(symbol, host, first, second);
            }
        }
    }
}

template <std::floating_point Value> void expect_ternary(const Ternary<Value>& function)
{
    for (const Value first : inputs<Value>())
    {
        for (const Value second : inputs<Value>())
        {
            for (const Value third : inputs<Value>())
            {
                expect_forwarded(function.symbol, function.host, first, second, third);
            }
        }
    }
}

class LibmExports : public ::testing::Test
{
  protected:
    void TearDown() override
    {
        std::feclearexcept(FE_ALL_EXCEPT);
        errno = 0;
    }
};

TEST_F(LibmExports, DoubleFunctionsForwardWithoutTouchingHostErrno)
{
    expect_unary(std::array<Unary<f64>, 7>{{{"_cos", ::cos},
                                            {"_sin", ::sin},
                                            {"_exp", ::exp},
                                            {"_exp2", ::exp2},
                                            {"_log", ::log},
                                            {"_log10", ::log10},
                                            {"_log2", ::log2}}});
    expect_binary(std::array<Binary<f64>, 2>{{{"_fmod", ::fmod}, {"_remainder", ::remainder}}});
    expect_ternary(Ternary<f64>{"_fma", ::fma});
}

TEST_F(LibmExports, SingleFunctionsForwardWithoutTouchingHostErrno)
{
    expect_unary(std::array<Unary<f32>, 7>{{{"_cosf", ::cosf},
                                            {"_sinf", ::sinf},
                                            {"_expf", ::expf},
                                            {"_exp2f", ::exp2f},
                                            {"_logf", ::logf},
                                            {"_log10f", ::log10f},
                                            {"_log2f", ::log2f}}});
    expect_binary(std::array<Binary<f32>, 2>{{{"_fmodf", ::fmodf}, {"_remainderf", ::remainderf}}});
    expect_ternary(Ternary<f32>{"_fmaf", ::fmaf});
}

TEST_F(LibmExports, ExtendedFunctionsForwardWithoutTouchingHostErrno)
{
    expect_unary(std::array<Unary<fext>, 13>{{{"_cosl", ::cosl},
                                              {"_sinl", ::sinl},
                                              {"_expl", ::expl},
                                              {"_exp2l", ::exp2l},
                                              {"_logl", ::logl},
                                              {"_log10l", ::log10l},
                                              {"_log2l", ::log2l},
                                              {"_ceill", ::ceill},
                                              {"_floorl", ::floorl},
                                              {"_truncl", ::truncl},
                                              {"_roundl", ::roundl},
                                              {"_rintl", ::rintl},
                                              {"_nearbyintl", ::nearbyintl}}});
    expect_binary(
        std::array<Binary<fext>, 2>{{{"_fmodl", ::fmodl}, {"_remainderl", ::remainderl}}});
    expect_ternary(Ternary<fext>{"_fmal", ::fmal});
}

TEST_F(LibmExports, CompilerRuntimeEntriesUseDarwinReturnRegisters)
{
    auto* const divide = exported<i128(i128, i128)>("___divti3");
    auto* const modulo = exported<i128(i128, i128)>("___modti3");
    auto* const divide_unsigned = exported<u128(u128, u128)>("___udivti3");
    auto* const modulo_unsigned = exported<u128(u128, u128)>("___umodti3");
    auto* const truncate = exported<u32(f32)>("___truncsfhf2");
    ASSERT_TRUE(divide && modulo && divide_unsigned && modulo_unsigned && truncate);
    const auto wide = (static_cast<i128>(0x0123456789abcdef) << 64) | 0xfedcba9876543210;
    EXPECT_TRUE(divide(-wide, 3) * 3 + modulo(-wide, 3) == -wide);
    EXPECT_TRUE(modulo(-wide, 3) <= 0 && modulo(-wide, 3) > -3);
    const auto minimum = static_cast<i128>(u128{1} << 127);
    EXPECT_TRUE(divide(minimum, -1) == minimum);
    EXPECT_TRUE(modulo(minimum, -1) == 0);
    const auto all_ones = ~u128{0};
    EXPECT_TRUE(divide_unsigned(all_ones, 10) * 10 + 5 == all_ones);
    EXPECT_TRUE(modulo_unsigned(all_ones, 10) == 5);
    // 1 + 2^-11 + 2^-23 is inexact: libgcc's own entry would leave AX undefined here.
    EXPECT_EQ(truncate(std::bit_cast<f32>(u32{0x3f801001})), 0x3c01U);
    EXPECT_EQ(truncate(-1e10F), 0xfc00U);
}

} // namespace
