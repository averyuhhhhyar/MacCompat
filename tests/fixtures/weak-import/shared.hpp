// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Each defining image gives these a different value, so a caller shows which copy it reached.
int shared_identity();
extern unsigned char shared_bytes[8];

#ifdef SHARED_IDENTITY
#ifndef SHARED_STRONG
__attribute__((weak))
#endif
int shared_identity()
{
    return SHARED_IDENTITY;
}
#ifndef SHARED_STRONG
__attribute__((weak))
#endif
unsigned char shared_bytes[8] = {0, 0, 0, SHARED_IDENTITY};
#endif
