// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stdint.h>
#include <time.h>

#ifdef __OBJC__
typedef id LogicCompatDispatchAttribute;
#else
typedef const void* LogicCompatDispatchAttribute;
#endif

#ifdef __cplusplus
extern "C"
{
#endif

    void logic_compat_dispatch_prepare(void);
    const void* logic_compat_dispatch_main_queue(void);
    const void* logic_compat_dispatch_timer_type(void);
    LogicCompatDispatchAttribute
    logic_compat_dispatch_queue_attr_make_with_qos_class(const void* attr, unsigned qos,
                                                         int relative_priority);
    void* logic_compat_dispatch_queue_create(const char* label, const void* attr);
    void logic_compat_dispatch_async(const void* queue, const void* block);
    void logic_compat_dispatch_after(uint64_t when, const void* queue, const void* block);
    void logic_compat_dispatch_once(intptr_t* predicate, const void* block);
    void logic_compat_dispatch_once_f(intptr_t* predicate, void* context, void (*function)(void*));
    uint64_t logic_compat_dispatch_time(uint64_t when, int64_t delta);
    uint64_t logic_compat_dispatch_walltime(const struct timespec* when, int64_t delta);
    void* logic_compat_dispatch_source_create(const void* type, uintptr_t handle,
                                              unsigned long mask, const void* queue);
    void logic_compat_dispatch_source_set_event_handler(const void* source, const void* block);
    void logic_compat_dispatch_source_set_timer(const void* source, uint64_t start,
                                                uint64_t interval, uint64_t leeway);
    void logic_compat_dispatch_resume(const void* source);
    void logic_compat_dispatch_source_cancel(const void* source);

#ifdef __cplusplus
}
#endif
