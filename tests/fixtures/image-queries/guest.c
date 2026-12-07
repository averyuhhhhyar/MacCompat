// SPDX-License-Identifier: GPL-3.0-or-later
typedef struct
{
    const char* path;
    const unsigned char* base;
    const char* name;
    const void* symbol;
} DlInfo;

extern unsigned char* getsectiondata(const void*, const char*, const char*, unsigned long*);
// Pass a misaligned Intel ABI output address without claiming it points to a C unsigned long.
extern unsigned char* getsectiondata_raw_output(const void*, const char*, const char*, void*);
__asm__(".text\n_getsectiondata_raw_output:\n jmp _getsectiondata");
extern int dladdr(const void*, DlInfo*);
extern int strcmp(const char*, const char*);
extern void* dlsym(void*, const char*);
extern const unsigned char replacement[16];
extern const unsigned char execute_only[];
extern const unsigned char _mh_execute_header[];

__attribute__((section("__DATA,__foreign"))) const void* foreign_header;
__attribute__((section("__DATA,__foreign"))) unsigned char* page_boundaries[2];
unsigned char zeros[8193];
__attribute__((section("__DATA,__app_marker"))) int app_marker = 37;

static int initialized = -1;
__attribute__((constructor)) static void inspect_before_main(void)
{
    unsigned long size;
    DlInfo info;
    initialized =
        dladdr(&app_marker, &info) && info.base == _mh_execute_header &&
        getsectiondata(info.base, "__DATA", "__app_marker", &size) == (unsigned char*)&app_marker &&
        size == sizeof(app_marker);
}

int main(int argc, char** argv)
{
    DlInfo main_image, library, info;
    if (initialized != 1 || (argc != 3 && argc != 4) || !dladdr(&app_marker, &main_image) ||
        strcmp(main_image.path, argv[1]) || main_image.base != _mh_execute_header ||
        strcmp(main_image.name, "app_marker") || main_image.symbol != &app_marker)
        return 10;
    if (!dladdr(replacement + 1, &library) || strcmp(library.path, argv[2]) ||
        library.base == main_image.base || strcmp(library.name, "replacement") ||
        library.symbol != replacement)
        return 11;
    if (!dladdr(replacement + 15, &info) ||
        strcmp(info.name, argc == 4 ? "replacement" : "local_record") ||
        info.symbol != replacement + (argc == 4 ? 0 : 8))
        return 12;
    if (!dladdr(library.base, &info) || strcmp(info.name, "__dso_handle") ||
        info.symbol != library.base)
        return 13;
    if (!dladdr(library.base + 1, &info) || info.name || info.symbol || info.base != library.base)
        return 14;

    unsigned long size = ~0UL;
    unsigned char* section = getsectiondata(library.base, "__TEXT", "__swift5_replace", &size);
    if (section != replacement || size != 16 || section[0] != 0x78 || section[8] != 0x32)
        return 20;
    if (getsectiondata(library.base, "__TEXT", "__swift5_replace_suffix", &size) != section)
        return 28;
    section = getsectiondata(library.base, "__DATA", "__unnamed", &size);
    if (!section || size != 8 || section[0] != 93 || !dladdr(section, &info) ||
        info.base != library.base || info.name || info.symbol)
        return 27;
    if (getsectiondata(main_image.base, "__DATA", "__app_marker", &size) !=
            (unsigned char*)&app_marker ||
        size != sizeof(app_marker))
        return 21;
    if (getsectiondata(main_image.base, "__DATA", "__common", &size) != zeros ||
        size != sizeof(zeros) || zeros[8192] != 0)
        return 22;
    zeros[8192] = 73;
    section = getsectiondata(main_image.base, "__DATA", "__common", &size);
    if (!section || section[8192] != 73)
        return 23;
    zeros[8192] = 0;

    size = 111;
    if (getsectiondata(library.base + 1, "__TEXT", "__swift5_replace", &size) ||
        getsectiondata(main_image.base, "__TEXT", "__swift5_replace", &size) ||
        getsectiondata((void*)1, "__TEXT", "__swift5_replace", &size) ||
        getsectiondata(library.base, (const char*)1, "__swift5_replace", &size) ||
        getsectiondata(library.base, "__TEXT", 0, &size) ||
        getsectiondata(library.base, "__DATA", "__swift5_replace", &size) ||
        getsectiondata(library.base, "__TEXT", "__swift5_replace", (void*)library.base) ||
        getsectiondata(library.base, "__TEXT", "__swift5_replace", 0) || size != 111)
        return 24;
    const void* host = dlsym((void*)-2L, "dladdr");
    if (!host || dladdr(host, &info) || dladdr(&info, &info) || dladdr(main_image.base, 0) ||
        dladdr(main_image.base, (DlInfo*)library.base) || info.base != library.base || info.name ||
        info.symbol)
        return 25;
    if (foreign_header && (dladdr(foreign_header, &info) ||
                           getsectiondata(foreign_header, "__DATA", "__app_marker", &size)))
        return 26;
    if (page_boundaries[0])
    {
        unsigned char* writable = page_boundaries[0];
        unsigned char* readonly = page_boundaries[1];
        DlInfo* output = (DlInfo*)(writable - 8);
        if (!dladdr(main_image.base, output) || output->base != main_image.base ||
            strcmp(output->name, "__dso_handle"))
            return 32;
        if (dladdr(main_image.base, (DlInfo*)(readonly - 8)) ||
            getsectiondata_raw_output(main_image.base, "__DATA", "__app_marker", readonly - 4))
            return 29;
        for (int i = -8; i < 24; ++i)
            if (readonly[i] != 0xa5)
                return 30;
    }
    if (!dladdr(execute_only, &info) || info.base != library.base || !info.name ||
        strcmp(info.name, "execute_only") || info.symbol != execute_only ||
        getsectiondata(library.base, "__XONLY", "__instructions", &size) || size != 111)
        return 31;
    return strcmp(library.name, "replacement") || strcmp(library.path, argv[2]);
}
