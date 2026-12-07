// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/socket.h>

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
