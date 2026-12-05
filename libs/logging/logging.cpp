// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>

#include <array>
#include <cstdlib>
#include <string_view>
#include <utility>

#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

namespace logic_compat
{
namespace
{

spdlog::level::level_enum configured_level(const char* value)
{
    using Level = spdlog::level::level_enum;
    static constexpr std::array<std::pair<std::string_view, Level>, 7> levels{{
        {"trace", Level::trace},
        {"debug", Level::debug},
        {"info", Level::info},
        {"warn", Level::warn},
        {"error", Level::err},
        {"critical", Level::critical},
        {"off", Level::off},
    }};

    if (value != nullptr)
    {
        for (const auto& [name, level] : levels)
        {
            if (name == value)
            {
                return level;
            }
        }
    }
    return spdlog::level::info;
}

} // namespace

void initialize_logging()
{
    auto logger = spdlog::get("logic-compat");
    if (!logger)
    {
        logger = spdlog::stderr_color_mt("logic-compat");
    }
    logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%n] [%l] %v");
    logger->set_level(configured_level(std::getenv("LOGIC_COMPAT_LOG_LEVEL")));
    spdlog::set_default_logger(std::move(logger));
}

void set_log_level(LogLevel level)
{
    spdlog::set_level(detail::to_spdlog_level(level));
}

} // namespace logic_compat
