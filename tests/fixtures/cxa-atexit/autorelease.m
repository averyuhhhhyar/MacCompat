// SPDX-License-Identifier: GPL-3.0-or-later
#include "fixture.h"
#import <Foundation/Foundation.h>

extern void* dlsym(void* handle, const char* symbol);

static void write_while_launched(void* byte)
{
    // The guest dylib is visible to RTLD_DEFAULT only while its launch is active.
    write_byte(dlsym((void*)-2L, "write_byte") ? byte : "?");
}

@interface LateExitProbe : NSObject
@end

@implementation LateExitProbe
- (void)dealloc
{
    write_byte("e");
    if (__cxa_atexit(write_while_launched, "f", &__dso_handle) != 0)
    {
        write_byte("!");
    }
    [super dealloc];
}
@end

static void autorelease_late_probe(void* byte)
{
    write_while_launched(byte);
    [[LateExitProbe new] autorelease];
}

@interface ExitProbe : NSObject
@end

@implementation ExitProbe
- (void)dealloc
{
    write_byte("d");
    if (__cxa_atexit(autorelease_late_probe, "c", &__dso_handle) != 0)
    {
        write_byte("!");
    }
    [super dealloc];
}
@end

int main(void)
{
    [[ExitProbe new] autorelease];
    if (__cxa_atexit(write_byte, "m", &__dso_handle) != 0)
    {
        return 1;
    }
    write_byte("R");
    return 73;
}
