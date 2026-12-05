// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/corefoundation/string.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct MaccompatCFRunLoop* MaccompatCFRunLoopRef;
    typedef struct MaccompatCFRunLoopSource* MaccompatCFRunLoopSourceRef;

    typedef struct
    {
        MaccompatCFIndex version;
        void* info;
        const void* (*retain)(const void*);
        void (*release)(const void*);
        MaccompatCFStringRef (*copy_description)(const void*);
        unsigned char (*equal)(const void*, const void*);
        unsigned long (*hash)(const void*);
        void (*schedule)(void*, MaccompatCFRunLoopRef, MaccompatCFStringRef);
        void (*cancel)(void*, MaccompatCFRunLoopRef, MaccompatCFStringRef);
        void (*perform)(void*);
    } MaccompatCFRunLoopSourceContext;

    enum
    {
        MACCOMPAT_CF_RUN_LOOP_FINISHED = 1,
        MACCOMPAT_CF_RUN_LOOP_STOPPED = 2,
        MACCOMPAT_CF_RUN_LOOP_TIMED_OUT = 3,
        MACCOMPAT_CF_RUN_LOOP_HANDLED_SOURCE = 4
    };

    // Borrowed current loop. All operations are confined to its owning thread.
    MaccompatCFRunLoopRef logic_compat_cf_run_loop_get_current(void);

    // Returns an owned source or null. Supports version 0 and only the perform
    // callback; info is borrowed. Use logic_compat_cf_release for ownership.
    MaccompatCFRunLoopSourceRef
    logic_compat_cf_run_loop_source_create(MaccompatCFAllocatorRef allocator,
                                           MaccompatCFIndex order,
                                           MaccompatCFRunLoopSourceContext* context);

    // The loop retains one source in the default mode. Other additions are ignored.
    void logic_compat_cf_run_loop_add_source(MaccompatCFRunLoopRef loop,
                                             MaccompatCFRunLoopSourceRef source,
                                             MaccompatCFStringRef mode);
    void logic_compat_cf_run_loop_remove_source(MaccompatCFRunLoopRef loop,
                                                MaccompatCFRunLoopSourceRef source,
                                                MaccompatCFStringRef mode);
    void logic_compat_cf_run_loop_source_signal(MaccompatCFRunLoopSourceRef source);
    void logic_compat_cf_run_loop_stop(MaccompatCFRunLoopRef loop);

    // Poll or run for up to one second. Nested runs and other modes return Finished.
    int logic_compat_cf_run_loop_run_in_mode(MaccompatCFStringRef mode, double seconds,
                                             unsigned char return_after_source);

#ifdef __cplusplus
}
#endif
