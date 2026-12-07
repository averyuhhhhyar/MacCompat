// SPDX-License-Identifier: GPL-3.0-or-later
#include "timezone.hpp"
#include "timezone_rules.h"

#include <logic_compat/darwin/io.hpp>

#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>

#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace logic_compat::runtime
{
namespace
{
static_assert(sizeof(DarwinTm) == 56 && alignof(DarwinTm) == 8 && offsetof(DarwinTm, isdst) == 32 &&
              offsetof(DarwinTm, gmtoff) == 40 && offsetof(DarwinTm, zone) == 48);
constexpr char unspecified[] = "   ";
constexpr std::string_view zone_directory = "/usr/share/zoneinfo/";
long seconds_west = 0;
std::array<const char*, 2> zone_names{unspecified, unspecified};
static_assert(sizeof(seconds_west) == 8 && sizeof(zone_names) == 16);

void reset_globals() noexcept
{
    zone_names.fill(unspecified);
    seconds_west = 0;
}

class Descriptor
{
  public:
    explicit Descriptor(int fd) noexcept : value(fd)
    {
    }
    ~Descriptor()
    {
        if (value >= 0)
        {
            const int saved = errno;
            ::close(value);
            errno = saved;
        }
    }
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    const int value;
};

struct FileVersion
{
    dev_t device;
    ino_t inode;
    off_t size;
    time_t change_seconds;
    long change_nanos;
    bool operator==(const FileVersion&) const = default;
};

int open_named_zone(const char* name)
{
    const Descriptor directory(::open(zone_directory.data(), O_PATH | O_DIRECTORY | O_CLOEXEC));
    if (directory.value < 0)
    {
        return -1;
    }
    constexpr open_how how{.flags = O_RDONLY | O_NONBLOCK | O_CLOEXEC,
                           .mode = 0,
                           .resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS};
    return static_cast<int>(::syscall(SYS_openat2, directory.value, name, &how, sizeof(how)));
}

struct ZoneSession
{
    std::optional<std::string> selection;
    std::optional<FileVersion> version;
    std::unique_ptr<TimezoneRules, decltype(&std::free)> rules{nullptr, &std::free};
    std::set<std::string, std::less<>> abbreviations;

    const char* intern(const char* name)
    {
        if (!name)
        {
            return unspecified;
        }
        const auto found = abbreviations.find(name);
        return found == abbreviations.end() ? abbreviations.emplace(name).first->c_str()
                                            : found->c_str();
    }

    int refresh()
    {
        const char* env = guest_getenv("TZ");
        constexpr size_t max_length = 1024;
        const size_t length = env ? ::strnlen(env, max_length + 1) : 0;
        if (length > max_length)
        {
            return ENAMETOOLONG;
        }
        const std::string_view key = env ? std::string_view(env, length) : "/etc/localtime";
        const char* name = env;
        if (env && *env)
        {
            std::string_view path = key;
            if (path.starts_with(':'))
            {
                path.remove_prefix(1);
            }
            if (path.starts_with(zone_directory))
            {
                path.remove_prefix(zone_directory.size());
            }
            if (path.empty() || path.starts_with('/') || path == ".." || path.starts_with("../") ||
                path.ends_with("/..") || path.contains("/../"))
            {
                return EINVAL;
            }
            name = path.data();
        }
        std::optional<FileVersion> current;
        TimezoneRules* parsed = nullptr;
        TimezoneNames metadata{};
        if (!env || *env)
        {
            const Descriptor file(
                env ? open_named_zone(name)
                    : ::open("/etc/localtime", O_RDONLY | O_NONBLOCK | O_CLOEXEC));
            struct stat status{};
            if (file.value < 0 || ::fstat(file.value, &status) != 0)
            {
                return errno;
            }
            if (!S_ISREG(status.st_mode))
            {
                return EINVAL;
            }
            current = {status.st_dev, status.st_ino, status.st_size, status.st_ctim.tv_sec,
                       status.st_ctim.tv_nsec};
            if (selection == key && current == version)
            {
                return 0;
            }
            if (int error = read_timezone_rules(file.value, status.st_size, &parsed, &metadata))
            {
                return error;
            }
        }
        else if (selection == key)
        {
            return 0;
        }
        decltype(rules) replacement(parsed, &std::free);
        const std::array names{intern(metadata.names[0]), intern(metadata.names[1])};
        selection.emplace(key);
        version = current;
        rules = std::move(replacement);
        zone_names = names;
        seconds_west = metadata.seconds_west;
        return 0;
    }
};

std::mutex zone_mutex;
std::optional<ZoneSession> session;

int update(const int64_t* stamp, DarwinTm* output)
{
    const std::scoped_lock lock(zone_mutex);
    if (!session)
    {
        return EINVAL;
    }
    int error;
    try
    {
        error = session->refresh();
    }
    catch (const std::bad_alloc&)
    {
        error = ENOMEM;
    }
    if (error)
    {
        session->selection.reset();
        reset_globals();
        return error;
    }
    if (!output)
    {
        return 0;
    }
    DarwinTm value{};
    if (int failure = convert_timezone(session->rules.get(), *stamp, &value))
    {
        return failure;
    }
    try
    {
        value.zone = session->intern(value.zone);
    }
    catch (const std::bad_alloc&)
    {
        return ENOMEM;
    }
    if (zone_names[value.isdst] != value.zone)
    {
        zone_names[value.isdst] = value.zone;
    }
    *output = value;
    return 0;
}

int darwin_error(int error) noexcept
{
    switch (error)
    {
    case ENOENT:
        return 2;
    case EINTR:
        return 4;
    case ENOMEM:
        return 12;
    case EACCES:
        return 13;
    case EFAULT:
        return 14;
    case EXDEV:
    case ENOTDIR:
    case EINVAL:
        return 22;
    case ENFILE:
        return 23;
    case EMFILE:
        return 24;
    case EAGAIN:
        return 35;
    case ELOOP:
        return 62;
    case ENAMETOOLONG:
        return 63;
    case EOVERFLOW:
        return 84;
    default:
        return 5; // EIO
    }
}

void finish(int error, int saved) noexcept
{
    if (error)
    {
        *logic_compat_darwin_error() = darwin_error(error);
    }
    errno = saved;
}

void guest_tzset() noexcept
{
    const int saved = errno;
    finish(update(nullptr, nullptr), saved);
}

DarwinTm* guest_localtime_r(const int64_t* stamp, DarwinTm* output) noexcept
{
    const int saved = errno;
    const int error = stamp && output ? update(stamp, output) : EFAULT;
    finish(error, saved);
    return error ? nullptr : output;
}
} // namespace

void begin_timezone()
{
    const std::scoped_lock lock(zone_mutex);
    session.emplace();
    reset_globals();
}

void end_timezone() noexcept
{
    const std::scoped_lock lock(zone_mutex);
    reset_globals();
    session.reset();
}

void append_timezone_symbols(std::vector<macho::HostSymbol>& system)
{
    system.insert(system.end(),
                  {{"_timezone", reinterpret_cast<uptr>(&seconds_west), sizeof(seconds_west)},
                   {"_tzname", reinterpret_cast<uptr>(zone_names.data()), sizeof(zone_names)},
                   macho::host_function("_tzset", &guest_tzset),
                   macho::host_function("_localtime_r", &guest_localtime_r)});
}
} // namespace logic_compat::runtime
