// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/os_log/exports.hpp>

#include <openssl/hmac.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/mman.h>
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

constexpr auto invalid_id = std::numeric_limits<std::uint64_t>::max();
constexpr std::uint64_t exclusive_id = 0xeeeeb0b5b2b2eeee;

std::uint64_t generate_signpost_id(::id handle) noexcept
{
    try
    {
        if (handle && find_log(handle))
        {
            static std::atomic<std::uint64_t> next{1};
            for (;;)
            {
                const auto value = next.fetch_add(1, std::memory_order_relaxed);
                if (value != 0 && value != invalid_id && value != exclusive_id)
                {
                    return value;
                }
            }
        }
    }
    catch (...)
    {
    }
    return invalid_id;
}

bool signpost_enabled(::id handle) noexcept
{
    try
    {
        return handle && should_log(LogLevel::trace) && find_log(handle);
    }
    catch (...)
    {
        return false;
    }
}

using SignpostKey = std::array<unsigned char, 32>;

const SignpostKey& process_key()
{
    struct KeyPage
    {
        SignpostKey bytes;
        bool ready;
    };
    // A child starts with an uninitialized key even when a PID namespace reuses the parent's PID.
    static const auto page = []
    {
        auto* mapping = mmap(nullptr, sizeof(KeyPage), PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping == MAP_FAILED)
        {
            throw std::runtime_error("signpost correlation key unavailable");
        }
        const auto release = [](KeyPage* key)
        {
            munmap(key, sizeof(KeyPage));
        };
        std::unique_ptr<KeyPage, decltype(release)> key(new (mapping) KeyPage{}, release);
        if (madvise(mapping, sizeof(KeyPage), MADV_WIPEONFORK) != 0)
        {
            throw std::runtime_error("cannot isolate signpost correlation key");
        }
        return key;
    }();
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    if (!page->ready)
    {
        if (RAND_priv_bytes(page->bytes.data(), page->bytes.size()) != 1)
        {
            throw std::runtime_error("signpost correlation key unavailable");
        }
        page->ready = true;
    }
    return page->bytes;
}

// IDs can be cast guest addresses. A keyed label correlates endpoints without exposing
// addresses or retaining an unbounded table of unfinished intervals.
auto signpost_label(::id handle, std::uint64_t id) -> std::optional<std::array<std::uint64_t, 2>>
{
    const auto& key = process_key();
    const std::array<std::uint64_t, 2> input{reinterpret_cast<std::uintptr_t>(handle), id};
    std::array<unsigned char, 32> digest;
    if (!HMAC(EVP_sha256(), key.data(), key.size(),
              reinterpret_cast<const unsigned char*>(input.data()), sizeof(input), digest.data(),
              nullptr))
    {
        return std::nullopt;
    }
    std::array<std::uint64_t, 2> label;
    std::memcpy(label.data(), digest.data(), sizeof(label));
    return label;
}

bool trace_text(std::string_view text)
{
    // NEL, line separator and paragraph separator also split UTF-8 text records.
    if (text.size() > 256 || text.find("\xc2\x85") != text.npos ||
        text.find("\u2028") != text.npos || text.find("\u2029") != text.npos)
    {
        return false;
    }
    return std::ranges::none_of(text,
                                [](unsigned char c)
                                {
                                    return c < 0x20 || c == 0x7f;
                                });
}

auto signpost_message(std::string_view format, const std::uint8_t* data, std::uint32_t size)
    -> std::optional<std::string>
{
    const auto arg = format.find('%');
    if (arg == format.npos)
    {
        if ((!data && size == 0) || (size == 2 && data && data[0] == 0 && data[1] == 0))
        {
            return std::string{format};
        }
        return std::nullopt;
    }
    if (!data || size != 12 || data[1] != 1 || data[3] != 8 ||
        format.find('%', arg + 1) != format.npos)
    {
        return std::nullopt;
    }
    const auto conversion = format.substr(arg, 2);
    std::string_view replacement;
    if (conversion == "%s" && data[0] == 2 && data[2] == 0x20)
    {
        replacement = "<private>";
    }
    else if (conversion == "%p" && data[0] == 0 && data[2] == 0)
    {
        std::uint64_t address;
        std::memcpy(&address, data + 4, sizeof(address));
        replacement = address ? "<non-null>" : "<null>";
    }
    else
    {
        return std::nullopt;
    }
    std::string text{format};
    text.replace(arg, 2, replacement);
    return text;
}

void emit_signpost(const void*, ::id handle, std::uint8_t type, std::uint64_t id, const char* name,
                   const char* format, const std::uint8_t* data, std::uint32_t size) noexcept
{
    try
    {
        constexpr std::array phases{"event", "begin", "end"};
        if (!handle || !name || !should_log(LogLevel::trace) || id == 0 || id == invalid_id ||
            type >= phases.size())
        {
            return;
        }
        const auto* log = find_log(handle);
        if (!log)
        {
            return;
        }
        const std::string_view interval{name, strnlen(name, 257)};
        const std::string_view pattern{format ? format : "", format ? strnlen(format, 257) : 0};
        if (interval.empty() || !trace_text(interval) || !trace_text(pattern) ||
            !trace_text(log->first) || !trace_text(log->second))
        {
            return;
        }
        if (const auto text = signpost_message(pattern, data, size))
        {
            if (const auto label = signpost_label(handle, id))
            {
                log_runtime(LogLevel::trace, "os_signpost {}/{} {} {} id={:016x}{:016x} {}",
                            log->first, log->second, phases[type], interval, (*label)[0],
                            (*label)[1], *text);
            }
        }
    }
    catch (...)
    {
        // No exception may escape to the Swift runtime.
    }
}
} // namespace

auto exports() noexcept -> std::span<const macho::HostSymbol>
{
    static const std::array symbols{
        macho::host_function("_os_log_create", &create_log),
        macho::host_function("_os_log_type_enabled", &log_type_enabled),
        macho::host_function("__os_log_impl", &emit_log),
        macho::host_function("__os_log_error_impl", &emit_log),
        macho::host_function("_os_signpost_id_generate", &generate_signpost_id),
        macho::host_function("_os_signpost_enabled", &signpost_enabled),
        macho::host_function("__os_signpost_emit_with_name_impl", &emit_signpost)};
    return symbols;
}
} // namespace logic_compat::os_log
