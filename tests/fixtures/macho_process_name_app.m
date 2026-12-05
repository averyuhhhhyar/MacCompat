// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
@end
@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
- (signed char)isEqualToString:(NSString*)other;
- (int)intValue;
@end

typedef struct
{
    unsigned high;
    unsigned low;
} ProcessSerialNumber;

extern int getpid(void);
extern int GetProcessForPID(int pid, ProcessSerialNumber* serial);
extern int CopyProcessName(const ProcessSerialNumber* serial, const void** name);
extern void CFRelease(const void*);

static int name_matches(const ProcessSerialNumber* serial, const char* expected)
{
    const void* name = 0;
    if (CopyProcessName(serial, &name) != 0 || !name)
    {
        return 0;
    }
    const int matches =
        [(__bridge NSString*)name isEqualToString:[NSString stringWithUTF8String:expected]];
    CFRelease(name);
    return matches;
}

int main(int argc, const char* argv[])
{
    if (argc != 4)
    {
        return 1;
    }
    const int self = getpid();
    ProcessSerialNumber serial = {7, 9};
    if (GetProcessForPID(self, 0) != -50 || GetProcessForPID(0, &serial) != -600 ||
        GetProcessForPID(-1, &serial) != -600 || GetProcessForPID(2147483647, &serial) != -600 ||
        serial.high != 7 || serial.low != 9)
    {
        return 2;
    }
    if (GetProcessForPID(self, &serial) || serial.high || serial.low != (unsigned)self ||
        !name_matches(&serial, argv[1]))
    {
        return 3;
    }
    const ProcessSerialNumber current = {0, 2};
    if (!name_matches(&current, argv[1]))
    {
        return 4;
    }

    const int other = [[NSString stringWithUTF8String:argv[2]] intValue];
    if (other == self || GetProcessForPID(other, &serial) || serial.high ||
        serial.low != (unsigned)other || !name_matches(&serial, argv[3]))
    {
        return 5;
    }

    const ProcessSerialNumber bad = {1, (unsigned)self};
    const ProcessSerialNumber missing = {0, 2147483647};
    const ProcessSerialNumber overflow = {0, 0xffffffffU};
    const void* name = &serial;
    if (CopyProcessName(&current, 0) != -50 || CopyProcessName(0, &name) != -50 || name)
    {
        return 6;
    }
    name = &serial;
    if (CopyProcessName(&bad, &name) != -600 || name)
    {
        return 7;
    }
    name = &serial;
    if (CopyProcessName(&missing, &name) != -600 || name)
    {
        return 8;
    }
    name = &serial;
    return CopyProcessName(&overflow, &name) == -600 && !name ? 0 : 9;
}
