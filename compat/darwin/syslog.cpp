// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <sys/socket.h>
#include <sys/un.h>
#include <syslog.h>
#include <unistd.h>

namespace logic_compat::darwin
{
namespace
{
// libc's void syslog() cannot report a datagram size failure. Try the packet for
// large records so that a transport which accepts it retains the original priority and text.
void send_record(int facility, int level, char* body, usize size) noexcept
{
    if (size > 4096)
    {
        if ((::setlogmask(0) & LOG_MASK(level)) == 0)
        {
            return;
        }
        const int fd = ::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (fd >= 0)
        {
            sockaddr_un address{.sun_family = AF_UNIX, .sun_path = "/dev/log"};
            char header[16];
            const int count = std::snprintf(header, sizeof(header), "<%d>", facility | level);
            char separator[] = ": ";
            char* ident = ::program_invocation_short_name;
            iovec parts[]{{header, static_cast<usize>(count)},
                          {ident, std::strlen(ident)},
                          {separator, sizeof(separator) - 1},
                          {body, size}};
            msghdr packet{};
            packet.msg_iov = parts;
            packet.msg_iovlen = std::size(parts);
            ssize_t sent = -1;
            int error = 0;
            // Unconnected sendmsg can report EMSGSIZE before checking the receiver type.
            if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0)
            {
                do
                {
                    sent = ::sendmsg(fd, &packet, MSG_NOSIGNAL);
                } while (sent < 0 && errno == EINTR);
                error = errno;
            }
            ::close(fd);
            if (sent >= 0)
            {
                return;
            }
            if (error == EMSGSIZE)
            {
                ::syslog(facility | LOG_CRIT, "%s", "guest syslog message exceeds transport limit");
                return;
            }
        }
    }
    // Also supports syslog receivers configured for a stream socket.
    ::syslog(facility | level, "%s", body);
}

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
    // Desktop ASL limits the entire serialized record; this bound is on the body alone.
    constexpr i32 max_body_bytes = 8192000;
    if (length > max_body_bytes)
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
    send_record(facility, levels[priority], message, end);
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
