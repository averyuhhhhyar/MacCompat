// SPDX-License-Identifier: GPL-3.0-or-later
extern void* dlopen(const char* path, int mode);
extern void* dlsym(void* handle, const char* name);
extern int dlclose(void* handle);
extern char* dlerror(void);
extern int getpid(void);
extern void* __stderrp;

static const char legacy_path[] = "/usr/lib/libstdc++.6.dylib";
static const char legacy_symbol[] = "_ZNSs4_Rep20_S_empty_rep_storageE";
enum
{
    noload = 0x10,
    lazy_noload = 0x11
};
int only_in_main = 59;

static int error_reported_once(void)
{
    const char* message = dlerror();
    return message && *message && !dlerror();
}

static int check_host(void)
{
    void* system = dlopen("/usr/lib/libSystem.B.dylib", lazy_noload);
    if (!system)
    {
        return 10;
    }
    int (*pid)(void) = (int (*)(void))dlsym(system, "getpid");
    if (!pid || pid() != getpid() || dlsym(system, "__stderrp") != &__stderrp)
    {
        return 11;
    }
    if (dlsym(system, "only_in_main") || !error_reported_once() || dlclose(system) != 0)
    {
        return 12;
    }
    if (dlopen("/usr/lib/libSystem.B.dylib", noload | 0x40000000) || !error_reported_once())
    {
        return 13;
    }
    return 0;
}

static int check_loaded(void)
{
    void* legacy = dlopen(legacy_path, noload);
    void* alias = dlopen("/usr/lib/libstdc++.dylib", lazy_noload);
    if (!legacy || !alias || dlopen(legacy_path, lazy_noload) != legacy || dlclose(legacy) != 0)
    {
        return 20;
    }
    const unsigned long* rep = dlsym(legacy, legacy_symbol);
    const char* (*empty_text)(void) = (const char* (*)(void))dlsym(alias, "legacy_empty_text");
    if (!rep || !empty_text || (const char*)(rep + 3) != empty_text() || *empty_text() != '\0')
    {
        return 21;
    }
    if (dlclose(legacy) != 0 || dlsym(alias, legacy_symbol) != rep)
    {
        return 22;
    }
    const int* bias = dlsym(alias, "leaf_bias");
    int (*add)(int) = (int (*)(int))dlsym(alias, "leaf_add");
    if (!bias || *bias != 37 || !add || add(5) != 42)
    {
        return 23;
    }
    if (dlsym((void*)-2L, "only_in_main") != &only_in_main || dlsym(alias, "only_in_main") ||
        !error_reported_once())
    {
        return 24;
    }
    if (dlclose(alias) != 0 || dlclose(alias) == 0 || !error_reported_once())
    {
        return 25;
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        return 1;
    }
    const int status = check_host();
    if (status != 0)
    {
        return status;
    }
    if (argv[1][0] == 'P')
    {
        return check_loaded();
    }
    if (argv[1][0] != 'A' || dlopen(legacy_path, noload) || !error_reported_once() ||
        dlsym((void*)-2L, legacy_symbol) || !error_reported_once())
    {
        return 30;
    }
    return 0;
}
