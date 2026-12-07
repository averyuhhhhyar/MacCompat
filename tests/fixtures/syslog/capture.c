// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>

// Executable-local replacement for the Linux transport, so CTest does not write to the journal.
static void capture(int priority, const char* format, va_list arguments)
{
    printf("%d ", priority);
    vprintf(format, arguments);
    putchar('\n');
}

void syslog(int priority, const char* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    capture(priority, format, arguments);
    va_end(arguments);
}

void __syslog_chk(int priority, int flag, const char* format, ...)
{
    (void)flag;
    va_list arguments;
    va_start(arguments, format);
    capture(priority, format, arguments);
    va_end(arguments);
}

// Exercise the libc fallback and the distinct oversized-datagram diagnostic.
extern int __real_connect(int, const struct sockaddr*, socklen_t);
int __wrap_connect(int fd, const struct sockaddr* addr, socklen_t len)
{
    if (addr && len == sizeof(struct sockaddr_un) && addr->sa_family == AF_UNIX &&
        strcmp(((const struct sockaddr_un*)addr)->sun_path, "/dev/log") == 0)
    {
        if (getenv("MACCOMPAT_TEST_SYSLOG_STREAM"))
        {
            errno = EPROTOTYPE;
            return -1;
        }
        return 0;
    }
    return __real_connect(fd, addr, len);
}

ssize_t __wrap_sendmsg(int fd, const struct msghdr* packet, int flags)
{
    (void)fd;
    (void)flags;
    size_t bytes = 0;
    for (size_t i = 0; i < packet->msg_iovlen; ++i)
    {
        bytes += packet->msg_iov[i].iov_len;
    }
    errno = bytes > 8192 ? EMSGSIZE : EPROTOTYPE;
    return -1;
}
