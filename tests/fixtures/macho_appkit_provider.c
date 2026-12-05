// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/runtime.h>

MaccompatObject NSApp;
int (*maccompat_host_application_main)(int, const char**);

int NSApplicationMain(int argc, const char** argv)
{
    if (!maccompat_host_application_main)
    {
        return 1;
    }
    return maccompat_host_application_main(argc, argv);
}

#ifdef MACCOMPAT_COLOR_INITIALIZERS
unsigned maccompat_fixture_initial_color;

__attribute__((constructor)) static void initialize_color(void)
{
#ifdef MACCOMPAT_COLOR_INVALID_PLAN
    __builtin_trap();
#else
    if (NSApp)
    {
        maccompat_fixture_initial_color = 0xe02145U;
    }
#endif
}
#endif

// Symbol identities for the binder; these are replaced before guest messaging.
unsigned long ns_application_class __asm__("_OBJC_CLASS_$_NSApplication");
unsigned long ns_window_class __asm__("_OBJC_CLASS_$_NSWindow");
unsigned long ns_view_class __asm__("_OBJC_CLASS_$_NSView");
unsigned long ns_view_metaclass __asm__("_OBJC_METACLASS_$_NSView");
