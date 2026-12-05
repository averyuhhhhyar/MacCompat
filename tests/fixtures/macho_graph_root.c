// SPDX-License-Identifier: GPL-3.0-or-later

extern char maccompat_graph_tail[];
extern char maccompat_graph_middle[];

char* const maccompat_root_tail = maccompat_graph_tail + 5;
char* const maccompat_root_middle = maccompat_graph_middle + 7;

#ifdef MACCOMPAT_GRAPH_INITIALIZERS
int maccompat_root_state = 19;

__attribute__((constructor)) static void maccompat_root_init(void)
{
    maccompat_root_state = 20;
}
#endif
