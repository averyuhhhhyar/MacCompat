// SPDX-License-Identifier: GPL-3.0-or-later
#ifdef FILE_PROVIDER
int sqlite3_threadsafe(void)
{
    return 47;
}
#else
extern int sqlite3_threadsafe(void);

int main(void)
{
    return sqlite3_threadsafe();
}
#endif
