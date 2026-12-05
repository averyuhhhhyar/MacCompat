// SPDX-License-Identifier: GPL-3.0-or-later

extern char maccompat_graph_tail[];
extern char maccompat_graph_middle[];

char* const maccompat_root_tail = maccompat_graph_tail + 5;
char* const maccompat_root_middle = maccompat_graph_middle + 7;

#ifdef MACCOMPAT_GRAPH_INITIALIZERS
#include "macho_initializer_fixture.h"

char maccompat_root_state = 19;

MACCOMPAT_FIXTURE_INITIALIZER(maccompat_root_init)
{
    maccompat_root_state = maccompat_fixture_arguments_ok(argc, argv, envp, apple, vars) &&
                                   maccompat_root_tail[-5] == 43 &&
                                   maccompat_root_middle[-7] == 18 && maccompat_root_state == 19
                               ? 20
                               : 0;
}

#ifdef MACCOMPAT_GRAPH_EXECUTABLE
#ifdef MACCOMPAT_GRAPH_GETPID
extern int getpid(void);
int maccompat_fixture_pid;
#endif

#ifdef MACCOMPAT_GRAPH_WRITE
#include "macho_write_fixture.h"

extern long write(int descriptor, const void* bytes, unsigned long size);
extern int* __error(void);
struct MaccompatWriteFixture maccompat_fixture_write;

static void maccompat_check_write(void)
{
    static const char payload[] = MACCOMPAT_FIXTURE_WRITE_PAYLOAD;
    int* const error = __error();
    *error = 123;
    maccompat_fixture_write.written =
        write(maccompat_fixture_write.output_fd, payload, sizeof(payload) - 1);
    maccompat_fixture_write.success_errno = *error;
    maccompat_fixture_write.invalid_result = write(-1, payload, 1);
    maccompat_fixture_write.invalid_errno = *error;
    maccompat_fixture_write.blocked_result = write(maccompat_fixture_write.full_fd, payload, 1);
    maccompat_fixture_write.blocked_errno = *error;
}
#endif

#ifdef MACCOMPAT_GRAPH_OBJC
extern int maccompat_fixture_objc_run(void);
#endif

#ifdef MACCOMPAT_GRAPH_CFSTRING
extern int maccompat_fixture_cf_run(void);
#endif

#ifdef MACCOMPAT_GRAPH_RUN_LOOP
extern int maccompat_fixture_run_loop_run(void);
#endif
#ifdef MACCOMPAT_GRAPH_WINDOW
extern int maccompat_fixture_window_run(void);
#endif

int maccompat_fixture_main(int argc, const char* argv[], const char* envp[], const char* apple[])
{
    if (argc != 2 || !argv || !argv[0] || argv[0][0] != 'f' || !argv[1] || argv[1][0] != 'e' ||
        argv[2] || !envp || !envp[0] || envp[0][0] != 'e' || envp[1] || !apple || !apple[0] ||
        apple[0][0] != 'a' || apple[1] || maccompat_root_tail[-5] != 43 ||
        maccompat_root_middle[-7] != 18 || maccompat_root_state != 20)
    {
        return 1;
    }
#ifdef MACCOMPAT_GRAPH_GETPID
    maccompat_fixture_pid = getpid();
    if (maccompat_fixture_pid <= 0)
    {
        return 2;
    }
#endif
#ifdef MACCOMPAT_GRAPH_WRITE
    maccompat_check_write();
#endif
#ifdef MACCOMPAT_GRAPH_OBJC
    if (!maccompat_fixture_objc_run())
    {
        return 3;
    }
#endif
#ifdef MACCOMPAT_GRAPH_CFSTRING
    if (!maccompat_fixture_cf_run())
    {
        return 4;
    }
#endif
#ifdef MACCOMPAT_GRAPH_RUN_LOOP
    if (!maccompat_fixture_run_loop_run())
    {
        return 5;
    }
#endif
#ifdef MACCOMPAT_GRAPH_WINDOW
    if (!maccompat_fixture_window_run())
    {
        return 6;
    }
#endif
    maccompat_root_state = 21;
    return 73;
}
#endif
#endif
