// SPDX-License-Identifier: GPL-3.0-or-later
extern void* AADecompressionInputStreamOpen(void*, unsigned long long, int);

// A nonlazy reference must fail during binding even for classic fixups.
void* (*volatile required_decompressor)(void*, unsigned long long,
                                        int) = AADecompressionInputStreamOpen;

int main(void)
{
    return required_decompressor ? 73 : 1;
}
