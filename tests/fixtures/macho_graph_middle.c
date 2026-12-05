// SPDX-License-Identifier: GPL-3.0-or-later

extern char maccompat_graph_tail[];

char maccompat_graph_middle[16] = {17};
char* const maccompat_middle_slot = maccompat_graph_tail + 3;

#ifdef MACCOMPAT_GRAPH_INITIALIZERS
#include "macho_initializer_fixture.h"

MACCOMPAT_FIXTURE_INITIALIZER(maccompat_middle_init)
{
    maccompat_graph_middle[0] = maccompat_fixture_arguments_ok(argc, argv, envp, apple, vars) &&
                                        maccompat_middle_slot[-3] == 43 &&
                                        maccompat_graph_middle[0] == 17
                                    ? 18
                                    : 0;
}
#endif
