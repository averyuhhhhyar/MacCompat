// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/logging.hpp>
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/os_log/exports.hpp>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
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

extern "C" id logic_compat_default_log();

namespace logic_compat::os_log
{
namespace
{
using LogName = std::pair<std::string, std::string>;
using LogHandle = std::unique_ptr<std::remove_pointer_t<::id>, decltype(&::objc_release)>;
std::atomic<bool> signpost_crypto_live{false};

struct LogRegistry
{
    LogRegistry()
    {
        // Initialize Crypto before exposing a handle that an exit callback could retain.
        if (EVP_MD* digest = EVP_MD_fetch(nullptr, "SHA256", nullptr))
        {
            EVP_MD_free(digest);
            const auto stop = []
            {
                signpost_crypto_live.store(false);
            };
            signpost_crypto_live.store(OPENSSL_atexit(stop) == 1);
        }
    }
    ~LogRegistry()
    {
        signpost_crypto_live.store(false);
    }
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

const LogName default_name;

std::string log_label(const LogName& name)
{
    return &name == &default_name ? "default" : name.first + "/" + name.second;
}

const LogName* find_log(::id handle)
{
    if (handle == logic_compat_default_log())
    {
        return &default_name;
    }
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

// Intel Clang emits a two-byte summary/count, then a descriptor, width and
// unaligned payload per argument. ICU's numeric records use only 32-bit scalars.
auto log_message(const char* format, const std::uint8_t* data, std::uint32_t size)
    -> std::optional<std::string>
{
    if (!format || !data || size < 2)
    {
        return std::nullopt;
    }
    if (data[0] != 0)
    {
        if (const auto* text = public_string(format, data, size))
        {
            return std::string{text};
        }
        return std::nullopt;
    }
    const unsigned count = data[1];
    if (size != 2 + count * 6)
    {
        return std::nullopt;
    }
    std::string message;
    std::string_view pattern{format};
    unsigned index = 0;
    for (auto conversion = pattern.find('%'); conversion != pattern.npos;
         conversion = pattern.find('%'))
    {
        message.append(pattern.substr(0, conversion));
        pattern.remove_prefix(conversion + 1);
        if (pattern.starts_with('%'))
        {
            message += '%';
            pattern.remove_prefix(1);
            continue;
        }
        if (index == count)
        {
            return std::nullopt;
        }
        const auto* item = data + 2 + index * 6;
        if (item[0] != 0 || item[1] != 4)
        {
            return std::nullopt;
        }
        std::uint32_t value;
        std::memcpy(&value, item + 2, sizeof(value));
        if (pattern.starts_with('d'))
        {
            message += std::to_string(std::bit_cast<std::int32_t>(value));
            pattern.remove_prefix(1);
        }
        else if (pattern.starts_with("04X"))
        {
            message += spdlog::fmt_lib::format("{:04X}", value);
            pattern.remove_prefix(3);
        }
        else
        {
            return std::nullopt;
        }
        ++index;
    }
    if (index != count)
    {
        return std::nullopt;
    }
    message.append(pattern);
    return message;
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
            if (const auto text = log_message(format, data, size))
            {
                log_runtime(level, "os_log {}: {}", log_label(*name), *text);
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
        return handle && signpost_crypto_live.load() && should_log(LogLevel::trace) &&
               find_log(handle);
    }
    catch (...)
    {
        return false;
    }
}

using SignpostKey = std::array<unsigned char, 32>;

SignpostKey process_key()
{
    // Only the validity flag is wiped. An interrupted HMAC must never observe erased key bytes.
    using Valid = std::atomic<bool>;
    static_assert(Valid::is_always_lock_free);
    static const auto valid = []
    {
        auto* mapping = mmap(nullptr, sizeof(Valid), PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mapping == MAP_FAILED)
        {
            throw std::runtime_error("signpost correlation key unavailable");
        }
        if (madvise(mapping, sizeof(Valid), MADV_WIPEONFORK) != 0)
        {
            munmap(mapping, sizeof(Valid));
            throw std::runtime_error("cannot isolate signpost correlation key");
        }
        // Earlier atexit handlers may still trace; the kernel reclaims this page on exit.
        return new (mapping) Valid{false};
    }();
    static SignpostKey bytes;
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    if (!valid->load())
    {
        // A fork that interrupts generation must leave the flag clear in the child.
        valid->store(true);
        if (RAND_priv_bytes(bytes.data(), bytes.size()) != 1 || !valid->load())
        {
            valid->store(false);
            throw std::runtime_error("signpost correlation key unavailable");
        }
    }
    return bytes;
}

// IDs can be cast guest addresses. A keyed label correlates endpoints without exposing
// addresses or retaining an unbounded table of unfinished intervals.
auto signpost_label(::id handle, std::uint64_t id) -> std::optional<std::array<std::uint64_t, 2>>
{
    const auto key = process_key();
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
        if (!handle || !name || !signpost_crypto_live.load() || !should_log(LogLevel::trace) ||
            id == 0 || id == invalid_id || type >= phases.size())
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
                log_runtime(LogLevel::trace, "os_signpost {} {} {} id={:016x}{:016x} {}",
                            log_label(*log), phases[type], interval, (*label)[0], (*label)[1],
                            *text);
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
        // OS_LOG_DEFAULT takes the address of an opaque struct, with no indirection or addend.
        macho::HostSymbol{"__os_log_default",
                          reinterpret_cast<std::uintptr_t>(logic_compat_default_log())},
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
