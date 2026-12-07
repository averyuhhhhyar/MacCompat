// SPDX-License-Identifier: GPL-3.0-or-later
// abc precedes ab so that address-ordered insertion meets the longer name first.
int abc(void)
{
    return 4;
}

int ab(void)
{
    return 3;
}

// Dropped when the trie is rewritten, to make room for its extra node.
int export_prefix_spare(void)
{
    return 0;
}
