// SPDX-License-Identifier: GPL-3.0-or-later

extern void* dlsym(void* handle, const char* symbol);
extern int getpid(void);
extern int launch_dep_order;
extern int launch_next_sequence(void);
extern const void* const kCFBundleNameKey;

int launch_dep_argument_count = 47;
static void* const rtld_default = (void*)-2L;
static int initializer_saw_dependency;

__attribute__((constructor)) static void initialize(void)
{
    const int* order = dlsym(rtld_default, "launch_dep_order");
    initializer_saw_dependency = order == &launch_dep_order && *order == 1;
}

int main(void)
{
    if (!initializer_saw_dependency)
    {
        return 1;
    }
    int (*lookup_pid)(void) = (int (*)(void))dlsym(rtld_default, "getpid");
    int (*lookup_next)(void) = (int (*)(void))dlsym(rtld_default, "launch_next_sequence");
    if (!lookup_pid || lookup_pid != &getpid || lookup_pid() != getpid() || !lookup_next ||
        lookup_next != &launch_next_sequence || lookup_next() != 2)
    {
        return 2;
    }
    const void* const* bundle_name = dlsym(rtld_default, "kCFBundleNameKey");
    const int* main_export = dlsym(rtld_default, "launch_dep_argument_count");
    if (!bundle_name || bundle_name != &kCFBundleNameKey || !*bundle_name || !main_export ||
        main_export != &launch_dep_argument_count || *main_export != 47)
    {
        return 3;
    }
    if (dlsym(rtld_default, "missing_fixture_export") || dlsym(rtld_default, "_getpid") ||
        dlsym(rtld_default, "getuid") || dlsym(rtld_default, "kUTTypeApplication") ||
        dlsym(rtld_default, "") || dlsym(rtld_default, 0) || dlsym(0, "getpid") ||
        dlsym((void*)-1L, "getpid"))
    {
        return 4;
    }
    return 0;
}
