// SPDX-License-Identifier: GPL-3.0-or-later
#include "macho_run_loop_fixture.h"

struct MaccompatRunLoopBridge maccompat_fixture_host_run_loop;

MaccompatCFRunLoopRef CFRunLoopGetCurrent(void)
{
    return maccompat_fixture_host_run_loop.current();
}

MaccompatCFRunLoopSourceRef CFRunLoopSourceCreate(MaccompatCFAllocatorRef allocator,
                                                  MaccompatCFIndex order,
                                                  MaccompatCFRunLoopSourceContext* context)
{
    return maccompat_fixture_host_run_loop.create(allocator, order, context);
}

void CFRunLoopAddSource(MaccompatCFRunLoopRef loop, MaccompatCFRunLoopSourceRef source,
                        MaccompatCFStringRef mode)
{
    maccompat_fixture_host_run_loop.add(loop, source, mode);
}

void CFRunLoopRemoveSource(MaccompatCFRunLoopRef loop, MaccompatCFRunLoopSourceRef source,
                           MaccompatCFStringRef mode)
{
    maccompat_fixture_host_run_loop.remove(loop, source, mode);
}

void CFRunLoopSourceSignal(MaccompatCFRunLoopSourceRef source)
{
    maccompat_fixture_host_run_loop.signal(source);
}

int CFRunLoopRunInMode(MaccompatCFStringRef mode, double seconds, unsigned char return_after_source)
{
    return maccompat_fixture_host_run_loop.run(mode, seconds, return_after_source);
}

void CFRunLoopStop(MaccompatCFRunLoopRef loop)
{
    maccompat_fixture_host_run_loop.stop(loop);
}

void CFRelease(const void* object)
{
    maccompat_fixture_host_run_loop.release(object);
}

MaccompatCFStringRef maccompat_fixture_default_run_loop_mode(void)
{
    return maccompat_fixture_host_run_loop.default_mode;
}
