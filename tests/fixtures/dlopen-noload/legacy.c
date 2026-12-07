// SPDX-License-Identifier: GPL-3.0-or-later
// The legacy empty string starts after its three-word Intel representation header.
unsigned long _ZNSs4_Rep20_S_empty_rep_storageE[4];

const char* legacy_empty_text(void)
{
    return (const char*)(_ZNSs4_Rep20_S_empty_rep_storageE + 3);
}
