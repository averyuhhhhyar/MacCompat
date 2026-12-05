// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>

#include <string>

#include <gtest/gtest.h>

TEST(ProjectLogging, CompileTimeAndRuntimeFormatsAreDistinct)
{
    logic_compat::initialize_logging();
    logic_compat::set_log_level(logic_compat::LogLevel::off);

    logic_compat::log_info("integer {} and float {:.2f}", 7, 1.25);
    const std::string runtime_format = "runtime value {:04d}";
    logic_compat::log_runtime(logic_compat::LogLevel::info, runtime_format, 12);

    SUCCEED();
}

TEST(ProjectLogging, DebugMacroDoesNotEvaluateArgumentsWhenCompiledOut)
{
    logic_compat::initialize_logging();
    logic_compat::set_log_level(logic_compat::LogLevel::off);

    int evaluated = 0;
    LOGIC_COMPAT_DEBUG("value {}", ++evaluated);

#if SPDLOG_ACTIVE_LEVEL > SPDLOG_LEVEL_DEBUG
    EXPECT_EQ(evaluated, 0);
#else
    EXPECT_EQ(evaluated, 1);
#endif
}

TEST(ProjectLogging, DisabledRuntimeLogDoesNotParseItsFormat)
{
    logic_compat::initialize_logging();
    logic_compat::set_log_level(logic_compat::LogLevel::off);

    EXPECT_NO_THROW(logic_compat::log_runtime(logic_compat::LogLevel::info, "{", 12));
}
