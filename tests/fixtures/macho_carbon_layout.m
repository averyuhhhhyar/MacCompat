// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free guest checks the Intel 'uchr' bytes behind Carbon's borrowed property.
__attribute__((objc_root_class))
@interface NSObject
@end

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)text;
- (signed char)isEqualToString:(NSString*)other;
@end

@interface NSData : NSObject
- (unsigned long)length;
@end

extern unsigned char LMGetKbdType(void);
extern const void* TISCopyCurrentKeyboardLayoutInputSource(void);
extern const void* TISGetInputSourceProperty(const void* source, NSString* key);
extern NSString* const kTISPropertyUnicodeKeyLayoutData;
extern NSString* const kTISNotifySelectedKeyboardInputSourceChanged;
extern const unsigned char* CFDataGetBytePtr(const void* data);
extern const void* CFRetain(const void* object);
extern void CFRelease(const void* object);

static unsigned read16(const unsigned char* bytes)
{
    return (unsigned)bytes[0] | ((unsigned)bytes[1] << 8);
}

static unsigned read32(const unsigned char* bytes)
{
    return read16(bytes) | (read16(bytes + 2) << 16);
}

static unsigned character(const unsigned char* bytes, unsigned long length, unsigned key,
                          unsigned modifiers)
{
    if (length < 264 || read16(bytes) != 0x1002 || read32(bytes + 8) != 1)
        return 0;

    const unsigned modifier_offset = read32(bytes + 20);
    const unsigned table_index = read32(bytes + 24);
    if (modifier_offset > length - 264 || table_index > length - 8 ||
        read16(bytes + modifier_offset) != 0x3001 || read16(bytes + table_index) != 0x4001 ||
        read32(bytes + modifier_offset + 4) != 256 || key >= read16(bytes + table_index + 2))
        return 0;

    const unsigned table = bytes[modifier_offset + 8 + modifiers];
    if (table >= read32(bytes + table_index + 4) || length - table_index < 12UL + 4UL * table)
        return 0;
    const unsigned offset = read32(bytes + table_index + 8 + 4 * table);
    if (offset > length || length - offset < 2UL * key + 2)
        return 0;
    return read16(bytes + offset + 2 * key);
}

int main(int argc, const char* argv[])
{
    const void* source = TISCopyCurrentKeyboardLayoutInputSource();
    if (argc == 2 && argv[1][0] == '-')
    {
        if (source)
        {
            CFRelease(source);
            return 1;
        }
        return 0;
    }
    if (!source)
        return 2;
    const void* retained = CFRetain(source);
    CFRelease(source);

    NSString* key = [NSString stringWithUTF8String:"TISPropertyUnicodeKeyLayoutData"];
    NSString* notice = [NSString
        stringWithUTF8String:"com.apple.Carbon.TISNotifySelectedKeyboardInputSourceChanged"];
    const void* property = TISGetInputSourceProperty(retained, key);
    const unsigned char* bytes = CFDataGetBytePtr(property);
    const unsigned long length = [(__bridge NSData*)property length];
    const unsigned expected = argc == 2 ? (unsigned char)argv[1][0] : 0;
    const int valid =
        LMGetKbdType() == 0 &&
        [kTISNotifySelectedKeyboardInputSourceChanged isEqualToString:notice] &&
        property == TISGetInputSourceProperty(retained, kTISPropertyUnicodeKeyLayoutData) &&
        !TISGetInputSourceProperty(retained, notice) && !TISGetInputSourceProperty(retained, 0) &&
        !TISGetInputSourceProperty(0, key) && bytes && character(bytes, length, 49, 0) == ' ' &&
        character(bytes, length, 49, 2) == ' ' && character(bytes, length, 49, 8) == 0xfffe &&
        (argc != 2 || (character(bytes, length, 16, 0) == expected &&
                       character(bytes, length, 16, 2) == (expected & ~0x20U) &&
                       character(bytes, length, 16, 4) == (expected & ~0x20U) &&
                       character(bytes, length, 16, 6) == expected));
    CFRelease(retained);
    return valid ? 0 : 3;
}
