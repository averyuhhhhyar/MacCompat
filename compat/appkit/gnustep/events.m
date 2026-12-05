// SPDX-License-Identifier: GPL-3.0-or-later
#import <AppKit/AppKit.h>
#import <logic_compat/appkit/gnustep_support.h>

// The X11 backend reports the X keycode, which is the Linux evdev code plus
// eight. Guests expect the macOS virtual key code of the same physical key.
enum
{
    unknown_key = 0xffff,
    evdev_offset = 8
};

static const unsigned short evdev_to_mac[] = {
    [1] = 53,    [2] = 18,    [3] = 19,    [4] = 20,    [5] = 21,    [6] = 23,    [7] = 22,
    [8] = 26,    [9] = 28,    [10] = 25,   [11] = 29,   [12] = 27,   [13] = 24,   [14] = 51,
    [15] = 48,   [16] = 12,   [17] = 13,   [18] = 14,   [19] = 15,   [20] = 17,   [21] = 16,
    [22] = 32,   [23] = 34,   [24] = 31,   [25] = 35,   [26] = 33,   [27] = 30,   [28] = 36,
    [29] = 59,   [31] = 1,    [32] = 2,    [33] = 3,    [34] = 5,    [35] = 4,    [36] = 38,
    [37] = 40,   [38] = 37,   [39] = 41,   [40] = 39,   [41] = 50,   [42] = 56,   [43] = 42,
    [44] = 6,    [45] = 7,    [46] = 8,    [47] = 9,    [48] = 11,   [49] = 45,   [50] = 46,
    [51] = 43,   [52] = 47,   [53] = 44,   [54] = 60,   [55] = 67,   [56] = 58,   [57] = 49,
    [58] = 57,   [59] = 122,  [60] = 120,  [61] = 99,   [62] = 118,  [63] = 96,   [64] = 97,
    [65] = 98,   [66] = 100,  [67] = 101,  [68] = 109,  [87] = 103,  [88] = 111,  [96] = 76,
    [97] = 62,   [100] = 61,  [102] = 115, [103] = 126, [104] = 116, [105] = 123, [106] = 124,
    [107] = 119, [108] = 125, [109] = 121, [111] = 117, [125] = 55,  [126] = 54,
};
// The A key is virtual key 0, so it cannot be told from an empty table entry.
static const unsigned evdev_a = 30;

uint16_t logic_compat_macos_key_code(unsigned code)
{
    const unsigned evdev = code >= evdev_offset ? code - evdev_offset : 0;
    if (evdev == evdev_a)
    {
        return 0;
    }
    const unsigned count = sizeof(evdev_to_mac) / sizeof(evdev_to_mac[0]);
    return evdev < count && evdev_to_mac[evdev] != 0 ? evdev_to_mac[evdev] : unknown_key;
}

#pragma clang diagnostic push
// This category deliberately replaces GNUstep's accessor.
#pragma clang diagnostic ignored "-Wobjc-protocol-method-implementation"
@implementation NSEvent (LogicCompatKeyCodes)
- (unsigned short)keyCode
{
    if (event_type != NSKeyDown && event_type != NSKeyUp && event_type != NSFlagsChanged)
    {
        [NSException raise:NSInternalInconsistencyException
                    format:@"keyCode requested for non-keyboard event"];
    }
    return logic_compat_macos_key_code(event_data.key.key_code);
}
@end
#pragma clang diagnostic pop
