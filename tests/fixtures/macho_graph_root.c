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
    maccompat_root_state = 21;
    return 73;
}
#endif
#endif
