// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/objc/runtime.h>

MaccompatObject NSApp;

// Symbol identities for the binder; these are replaced before guest messaging.
unsigned long ns_application_class __asm__("_OBJC_CLASS_$_NSApplication");
unsigned long ns_window_class __asm__("_OBJC_CLASS_$_NSWindow");
