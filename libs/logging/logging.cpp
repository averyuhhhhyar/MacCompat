// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>

#include <algorithm>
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

auto configured_level(std::string_view value) noexcept -> spdlog::level::level_enum
{
    using Level = spdlog::level::level_enum;
    using Entry = std::pair<std::string_view, Level>;
    static constexpr std::array<Entry, 7> levels{{
        {"trace", Level::trace},
        {"debug", Level::debug},
        {"info", Level::info},
        {"warn", Level::warn},
        {"error", Level::err},
        {"critical", Level::critical},
        {"off", Level::off},
    }};

    const auto found = std::ranges::find(levels, value, &Entry::first);
    return found == levels.end() ? Level::info : found->second;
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
    const auto* level = std::getenv("LOGIC_COMPAT_LOG_LEVEL");
    logger->set_level(configured_level(level ? level : ""));
    spdlog::set_default_logger(std::move(logger));
}

void set_log_level(LogLevel level)
{
    spdlog::set_level(detail::to_spdlog_level(level));
}

} // namespace logic_compat
