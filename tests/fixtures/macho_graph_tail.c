// SPDX-License-Identifier: GPL-3.0-or-later

char maccompat_graph_tail[16] = {42};

#ifdef MACCOMPAT_GRAPH_INITIALIZERS
__attribute__((constructor)) static void maccompat_tail_init(void)
{
    maccompat_graph_tail[0] = 43;
}
#endif
