// SPDX-License-Identifier: GPL-3.0-or-later
// Exercise the IOKit error domain and the caller's output slot without an SDK.
extern int IOPMCopyAssertionsByProcess(const void** assertions_by_pid);

int main(void)
{
    static const char sentinel = 0;
    const void* assertions = &sentinel;
    if ((unsigned)IOPMCopyAssertionsByProcess(0) != 0xe00002c2U)
    {
        return 1;
    }
    if ((unsigned)IOPMCopyAssertionsByProcess(&assertions) != 0xe00002f0U ||
        assertions != &sentinel)
    {
        return 2;
    }
    return 0;
}
