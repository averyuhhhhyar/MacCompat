// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

#include <spdlog/spdlog.h>

#ifdef SPDLOG_USE_STD_FORMAT
#include <format>
#include <string>

#if !defined(__cpp_lib_format) || __cpp_lib_format < 202207L
#error "SPDLOG_USE_STD_FORMAT requires C++23 std::format support"
#endif
#else
#if !FMT_USE_CONSTEVAL
#error "MacCompat requires fmt compile-time format-string checking"
#endif
#endif

namespace logic_compat
{

#ifdef SPDLOG_USE_STD_FORMAT
template <typename... Args> using checked_format_string = std::format_string<Args...>;
#else
template <typename... Args> using checked_format_string = fmt::format_string<Args...>;
#endif

enum class LogLevel : unsigned char
{
    trace,
    debug,
    info,
    warning,
    error,
    critical,
    off
};

void initialize_logging();
void set_log_level(LogLevel level);

template <typename... Args>
void log_trace([[maybe_unused]] checked_format_string<Args...> format,
               [[maybe_unused]] Args&&... args)
{
#if SPDLOG_ACTIVE_LEVEL <= SPDLOG_LEVEL_TRACE
    spdlog::trace(format, std::forward<Args>(args)...);
#endif
}

template <typename... Args>
void log_debug([[maybe_unused]] checked_format_string<Args...> format,
               [[maybe_unused]] Args&&... args)
{
#if SPDLOG_ACTIVE_LEVEL <= SPDLOG_LEVEL_DEBUG
    spdlog::debug(format, std::forward<Args>(args)...);
#endif
}

template <typename... Args> void log_info(checked_format_string<Args...> format, Args&&... args)
{
    spdlog::info(format, std::forward<Args>(args)...);
}

template <typename... Args> void log_warn(checked_format_string<Args...> format, Args&&... args)
{
    spdlog::warn(format, std::forward<Args>(args)...);
}

template <typename... Args> void log_error(checked_format_string<Args...> format, Args&&... args)
{
    spdlog::error(format, std::forward<Args>(args)...);
}

template <typename... Args> void log_critical(checked_format_string<Args...> format, Args&&... args)
{
    spdlog::critical(format, std::forward<Args>(args)...);
}

namespace detail
{

template <typename Tuple, std::size_t N, std::size_t... Indices>
consteval void validate_format(const char (&format)[N], std::index_sequence<Indices...>)
{
#ifdef SPDLOG_USE_STD_FORMAT
    std::format_string<std::remove_cvref_t<std::tuple_element_t<Indices, Tuple>>...> validated(
        format);
#else
    fmt::format_string<std::remove_cvref_t<std::tuple_element_t<Indices, Tuple>>...> validated(
        format);
#endif
    (void)validated;
}

template <typename Tuple, std::size_t N> consteval void validate_format(const char (&format)[N])
{
    validate_format<Tuple>(format, std::make_index_sequence<std::tuple_size_v<Tuple>>{});
}

constexpr spdlog::level::level_enum to_spdlog_level(LogLevel level)
{
    switch (level)
    {
    case LogLevel::trace:
        return spdlog::level::trace;
    case LogLevel::debug:
        return spdlog::level::debug;
    case LogLevel::info:
        return spdlog::level::info;
    case LogLevel::warning:
        return spdlog::level::warn;
    case LogLevel::error:
        return spdlog::level::err;
    case LogLevel::critical:
        return spdlog::level::critical;
    case LogLevel::off:
        return spdlog::level::off;
    }
    return spdlog::level::off;
}

} // namespace detail

template <typename... Args>
void log_runtime(LogLevel level, std::string_view format, Args&&... args)
{
    const auto spdlog_level = detail::to_spdlog_level(level);
#ifdef SPDLOG_USE_STD_FORMAT
    if (!spdlog::should_log(spdlog_level))
    {
        return;
    }
    const auto message = std::vformat(format, std::make_format_args(args...));
    spdlog::log(spdlog_level, spdlog::string_view_t(message.data(), message.size()));
#else
    spdlog::log(spdlog_level, fmt::runtime(fmt::string_view(format.data(), format.size())),
                std::forward<Args>(args)...);
#endif
}

} // namespace logic_compat

#if SPDLOG_ACTIVE_LEVEL <= SPDLOG_LEVEL_TRACE
#define LOGIC_COMPAT_TRACE(...) ::logic_compat::log_trace(__VA_ARGS__)
#else
#define LOGIC_COMPAT_TRACE(format, ...)                                                            \
    do                                                                                             \
    {                                                                                              \
        using LogicCompatTraceArgs = decltype(std::forward_as_tuple(__VA_ARGS__));                 \
        ::logic_compat::detail::validate_format<LogicCompatTraceArgs>(format);                     \
    } while (false)
#endif

#if SPDLOG_ACTIVE_LEVEL <= SPDLOG_LEVEL_DEBUG
#define LOGIC_COMPAT_DEBUG(...) ::logic_compat::log_debug(__VA_ARGS__)
#else
#define LOGIC_COMPAT_DEBUG(format, ...)                                                            \
    do                                                                                             \
    {                                                                                              \
        using LogicCompatDebugArgs = decltype(std::forward_as_tuple(__VA_ARGS__));                 \
        ::logic_compat::detail::validate_format<LogicCompatDebugArgs>(format);                     \
    } while (false)
#endif
