// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdarg.h>
#include <stdio.h>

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
