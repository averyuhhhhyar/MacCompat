// SPDX-License-Identifier: GPL-3.0-or-later
#define BZ_NO_STDIO
#include "bzlib.h"

#ifdef FILE_PROVIDER
const char* BZ2_bzlibVersion(void)
{
    return "file";
}
#else
// Keep the import non-lazy in both encodings.
static const char* (*volatile version)(void) = BZ2_bzlibVersion;

int main(void)
{
    return version()[0] == 'f' ? 47 : 48;
}
#endif
