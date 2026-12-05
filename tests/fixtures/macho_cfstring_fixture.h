// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/corefoundation/string.h>

struct MaccompatCFStringBridge
{
    MaccompatCFStringRef (*create)(MaccompatCFAllocatorRef, const char*, MaccompatCFStringEncoding);
    MaccompatCFIndex (*length)(MaccompatCFStringRef);
    void (*release)(const void*);
};
