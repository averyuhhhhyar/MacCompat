// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include <array>
#include <cstring>
#include <memory>
#include <new>
#include <syslog.h>
#include <unistd.h>

namespace logic_compat::darwin
{
namespace
{
void vlog_message(i32 priority, const char* format, std::va_list arguments) noexcept
{
    constexpr std::array levels{LOG_EMERG,   LOG_ALERT,  LOG_CRIT, LOG_ERR,
                                LOG_WARNING, LOG_NOTICE, LOG_INFO, LOG_DEBUG};
    if (priority < 0 || static_cast<usize>(priority) >= levels.size())
    {
        return;
    }
    const int facility = ::getuid() == 0 ? LOG_DAEMON : LOG_USER;
    char local[512];
    const auto length = vprint_string(local, sizeof(local), format, arguments);
    if (length < 0)
    {
        return;
    }
    // Bound the message body before allocating. Desktop ASL applies its 8,192,000-byte
    // ceiling to the serialized record, including metadata; we do not serialize ASL.
    if (length > 8192000)
    {
        ::syslog(facility | LOG_CRIT, "%s", "guest syslog message exceeds size limit");
        return;
    }
    char* message = local;
    std::unique_ptr<char[]> storage;
    if (static_cast<usize>(length) >= sizeof(local))
    {
        const auto size = static_cast<usize>(length) + 1;
        storage.reset(new (std::nothrow) char[size]);
        if (!storage || vprint_string(storage.get(), size, format, arguments) != length)
        {
            return;
        }
        message = storage.get();
    }
    // ASL removes trailing newlines from Message values after substitution.
    auto end = std::strlen(message);
    while (end > 0 && message[end - 1] == '\n')
    {
        message[--end] = '\0';
    }
    ::syslog(facility | levels[priority], "%s", message);
}
} // namespace

void syslog_ext(i32 priority, const char* format, ...) noexcept
{
    std::va_list arguments;
    va_start(arguments, format);
    vlog_message(priority, format, arguments);
    va_end(arguments);
}
} // namespace logic_compat::darwin
