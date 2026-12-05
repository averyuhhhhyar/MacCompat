// SPDX-License-Identifier: GPL-3.0-or-later

char maccompat_graph_tail[16] = {42};

#ifdef MACCOMPAT_GRAPH_INITIALIZERS
#include "macho_initializer_fixture.h"

MACCOMPAT_FIXTURE_INITIALIZER(maccompat_tail_init)
{
    maccompat_graph_tail[0] = maccompat_fixture_arguments_ok(argc, argv, envp, apple, vars) &&
                                      maccompat_graph_tail[0] == 42
                                  ? 43
                                  : 0;
}
#endif
