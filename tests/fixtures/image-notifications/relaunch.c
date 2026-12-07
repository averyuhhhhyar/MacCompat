// SPDX-License-Identifier: GPL-3.0-or-later
extern void objc_addLoadImageFunc(void (*callback)(const void*));
struct address_info
{
    const char* name;
    const void* base;
    const char* symbol;
    const void* address;
};
extern int dladdr(const void*, struct address_info*);
extern const char descriptor[] __asm__("_$s8E11Probe0A10ReplayableMp");

unsigned calls;
static const void* expected_header;

static void observe(const void* header)
{
    if (header != expected_header)
    {
        __builtin_trap();
    }
    ++calls;
}

int main(void)
{
    struct address_info info;
    if (!dladdr(descriptor, &info))
    {
        return 1;
    }
    expected_header = info.base;
    objc_addLoadImageFunc(observe);
    return calls == 1 ? 73 : 1;
}
