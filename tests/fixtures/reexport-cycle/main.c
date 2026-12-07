// SPDX-License-Identifier: GPL-3.0-or-later
extern long write(int, const void*, unsigned long);
extern int umbrella_state;
extern int overlay_state;
struct ImageInfo
{
    const char* filename;
    const void* header;
    const char* symbol;
    const void* address;
};
extern int dladdr(const void*, struct ImageInfo*);
extern unsigned char* getsectiondata(const void*, const char*, const char*, unsigned long*);

int main(void)
{
    if (umbrella_state != 3 || overlay_state != 2)
    {
        return 1;
    }
    struct ImageInfo info = {0};
    unsigned long size = 0;
    if (!dladdr(&umbrella_state, &info) || !info.header)
    {
        return 2;
    }
    const unsigned char* data = getsectiondata(info.header, "__DATA", "__data", &size);
    const unsigned long start = (unsigned long)data;
    const unsigned long slot = (unsigned long)&umbrella_state;
    if (!data || size < sizeof(umbrella_state) || slot < start ||
        slot - start > size - sizeof(umbrella_state))
    {
        return 3;
    }
    write(1, "main\n", 5);
    return 73;
}
