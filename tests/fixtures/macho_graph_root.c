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
#endif
