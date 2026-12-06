// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/os_log/exports.hpp>

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>

namespace logic_compat::os_log
{
namespace
{
using LogName = std::pair<std::string, std::string>;
using LogHandle = std::unique_ptr<std::remove_pointer_t<::id>, decltype(&::objc_release)>;

struct LogRegistry
{
    std::mutex mutex;
    std::map<LogName, LogHandle> handles;
};

LogRegistry& registry()
{
    static LogRegistry logs;
    return logs;
}

::id create_log(const char* subsystem, const char* category) noexcept
{
    if (!subsystem || !category)
    {
        return nullptr;
    }
    try
    {
        auto& logs = registry();
        const std::scoped_lock lock(logs.mutex);
        LogName name{subsystem, category};
        if (const auto entry = logs.handles.find(name); entry != logs.handles.end())
        {
            return ::objc_retain(entry->second.get());
        }
        LogHandle handle{::objc_alloc_init(objc::gnu::lookup_class("NSObject")), &::objc_release};
        if (!handle)
        {
            return nullptr;
        }
        const auto entry = logs.handles.emplace(std::move(name), std::move(handle)).first;
        return ::objc_retain(entry->second.get());
    }
    catch (...)
    {
        return nullptr;
    }
}

const LogName* find_log(::id handle)
{
    auto& logs = registry();
    const std::scoped_lock lock(logs.mutex);
    for (const auto& [name, object] : logs.handles)
    {
        if (object.get() == handle)
        {
            // Names are immutable and entries live until process exit.
            return &name;
        }
    }
    return nullptr;
}

constexpr LogLevel log_level(std::uint8_t type)
{
    switch (type)
    {
    case 0x00: // Default
    case 0x01: // Info
        return LogLevel::info;
    case 0x02:
        return LogLevel::debug;
    case 0x10:
        return LogLevel::error;
    case 0x11:
        return LogLevel::critical;
    default:
        return LogLevel::off;
    }
}

bool should_log(LogLevel level)
{
    return level != LogLevel::off && spdlog::should_log(detail::to_spdlog_level(level));
}

bool log_type_enabled(::id handle, std::uint8_t type) noexcept
{
    try
    {
        return handle && should_log(log_level(type)) && find_log(handle);
    }
    catch (...)
    {
        return false;
    }
}

const char* public_string(const char* format, const std::uint8_t* data, std::uint32_t size)
{
    // Clang's Intel layout: non-scalar summary, one command, public object, pointer width.
    constexpr std::uint8_t header[]{0x02, 0x01, 0x42, sizeof(::id)};
    if (!format || std::strcmp(format, "%{public}@") != 0 || !data ||
        size != sizeof(header) + sizeof(::id) || std::memcmp(data, header, sizeof(header)) != 0)
    {
        return nullptr;
    }
    ::id object{};
    std::memcpy(&object, data + sizeof(header), sizeof(object));
    if (!object)
    {
        return "(null)";
    }
    if (!objc::gnu::message<BOOL>(object, "isKindOfClass:", objc::gnu::lookup_class("NSString")))
    {
        return nullptr;
    }
    return objc::gnu::message<const char*>(object, "UTF8String");
}

void emit_log(const void*, ::id handle, std::uint8_t type, const char* format,
              const std::uint8_t* data, std::uint32_t size) noexcept
{
    try
    {
        const auto level = log_level(type);
        if (!handle || !should_log(level))
        {
            return;
        }
        const auto* name = find_log(handle);
        if (name)
        {
            if (const char* text = public_string(format, data, size))
            {
                log_runtime(level, "os_log {}/{}: {}", name->first, name->second, text);
            }
        }
    }
    catch (...)
    {
        // Diagnostics must not throw through the guest's C ABI.
    }
}
} // namespace

auto exports() noexcept -> std::span<const macho::HostSymbol>
{
    static const std::array symbols{macho::host_function("_os_log_create", &create_log),
                                    macho::host_function("_os_log_type_enabled", &log_type_enabled),
                                    macho::host_function("__os_log_impl", &emit_log),
                                    macho::host_function("__os_log_error_impl", &emit_log)};
    return symbols;
}
} // namespace logic_compat::os_log
