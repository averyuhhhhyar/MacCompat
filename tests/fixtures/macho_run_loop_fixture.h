// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/corefoundation/run_loop.h>

struct MaccompatRunLoopBridge
{
    MaccompatCFRunLoopRef (*current)(void);
    MaccompatCFRunLoopSourceRef (*create)(MaccompatCFAllocatorRef, MaccompatCFIndex,
                                          MaccompatCFRunLoopSourceContext*);
    void (*add)(MaccompatCFRunLoopRef, MaccompatCFRunLoopSourceRef, MaccompatCFStringRef);
    void (*remove)(MaccompatCFRunLoopRef, MaccompatCFRunLoopSourceRef, MaccompatCFStringRef);
    void (*signal)(MaccompatCFRunLoopSourceRef);
    int (*run)(MaccompatCFStringRef, double, unsigned char);
    void (*stop)(MaccompatCFRunLoopRef);
    void (*release)(const void*);
    MaccompatCFStringRef default_mode;
};

struct MaccompatRunLoopResult
{
    int calls;
    int stopped;
    int unsignaled;
    int removed;
};
