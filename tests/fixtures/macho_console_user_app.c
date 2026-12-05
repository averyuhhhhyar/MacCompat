// SPDX-License-Identifier: GPL-3.0-or-later
extern const void* SCDynamicStoreCopyConsoleUser(const void*, unsigned*, unsigned*);

int main(void)
{
    const unsigned uid_sentinel = 0x13579bdfU;
    const unsigned gid_sentinel = 0x2468ace0U;
    unsigned uid = uid_sentinel;
    unsigned gid = gid_sentinel;

    if (SCDynamicStoreCopyConsoleUser(0, &uid, &gid) || uid != uid_sentinel || gid != gid_sentinel)
    {
        return 1;
    }
    if (SCDynamicStoreCopyConsoleUser(0, &uid, 0) || uid != uid_sentinel)
    {
        return 2;
    }
    if (SCDynamicStoreCopyConsoleUser(0, 0, &gid) || gid != gid_sentinel)
    {
        return 3;
    }
    return SCDynamicStoreCopyConsoleUser(0, 0, 0) ? 4 : 0;
}
