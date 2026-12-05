// SPDX-License-Identifier: GPL-3.0-or-later

extern char maccompat_graph_tail[];

char maccompat_graph_middle[16] = {17};
char* const maccompat_middle_slot = maccompat_graph_tail + 3;

#ifdef MACCOMPAT_GRAPH_INITIALIZERS
__attribute__((constructor)) static void maccompat_middle_init(void)
{
    maccompat_graph_middle[0] = 18;
}
#endif
