// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_run_loop_fixture.h"

extern MaccompatCFRunLoopRef CFRunLoopGetCurrent(void);
extern MaccompatCFRunLoopSourceRef CFRunLoopSourceCreate(MaccompatCFAllocatorRef, MaccompatCFIndex,
                                                         MaccompatCFRunLoopSourceContext*);
extern void CFRunLoopAddSource(MaccompatCFRunLoopRef, MaccompatCFRunLoopSourceRef,
                               MaccompatCFStringRef);
extern void CFRunLoopRemoveSource(MaccompatCFRunLoopRef, MaccompatCFRunLoopSourceRef,
                                  MaccompatCFStringRef);
extern void CFRunLoopSourceSignal(MaccompatCFRunLoopSourceRef);
extern int CFRunLoopRunInMode(MaccompatCFStringRef, double, unsigned char);
extern void CFRunLoopStop(MaccompatCFRunLoopRef);
extern void CFRelease(const void*);
extern MaccompatCFStringRef maccompat_fixture_default_run_loop_mode(void);

struct MaccompatRunLoopResult maccompat_fixture_run_loop_result;

static void perform(void* info)
{
    ++maccompat_fixture_run_loop_result.calls;
    CFRunLoopStop(info);
}

int maccompat_fixture_run_loop_run(void)
{
    const MaccompatCFRunLoopRef loop = CFRunLoopGetCurrent();
    const MaccompatCFStringRef mode = maccompat_fixture_default_run_loop_mode();
    if (!loop || !mode)
    {
        return 0;
    }
    MaccompatCFRunLoopSourceContext context = {.version = 1, .info = loop, .perform = perform};
    const MaccompatCFRunLoopSourceRef unsupported = CFRunLoopSourceCreate(0, 0, &context);
    if (unsupported)
    {
        CFRelease(unsupported);
        return 0;
    }
    context.version = 0;
    const MaccompatCFRunLoopSourceRef source = CFRunLoopSourceCreate(0, 0, &context);
    if (!source)
    {
        return 0;
    }
    CFRunLoopAddSource(loop, source, mode);
    CFRunLoopSourceSignal(source);
    CFRunLoopSourceSignal(source);
    // The loop must keep the source alive after the creating reference is gone.
    CFRelease(source);
    maccompat_fixture_run_loop_result.stopped = CFRunLoopRunInMode(mode, 1.0, 0);
    maccompat_fixture_run_loop_result.unsignaled = CFRunLoopRunInMode(mode, 0, 0);
    CFRunLoopRemoveSource(loop, source, mode);
    maccompat_fixture_run_loop_result.removed = CFRunLoopRunInMode(mode, 0, 0);
    return 1;
}
