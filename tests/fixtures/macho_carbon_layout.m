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
extern int UCKeyTranslate(const void* layout, unsigned short key, unsigned short action,
                          unsigned modifiers, unsigned keyboardType, unsigned options,
                          unsigned* deadKeyState, unsigned long capacity, unsigned long* length,
                          unsigned short* output);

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

static int translates(const void* snapshot, unsigned short key, unsigned modifiers,
                      unsigned expected)
{
    unsigned state = 12;
    unsigned long length = 1UL << 32;
    unsigned short output[2] = {0xabcd, 0xdcba};
    return UCKeyTranslate(snapshot, key, 3, modifiers, LMGetKbdType(), 0, &state, 2, &length,
                          output) == 0 &&
           state == 0 && output[1] == 0xdcba &&
           (expected == 0xfffe ? length == 0 && output[0] == 0xabcd
                               : length == 1 && output[0] == expected);
}

static int rejects_layout(const void* layout)
{
    unsigned state = 12;
    unsigned long length = 1UL << 32;
    unsigned short output = 0xabcd;
    return UCKeyTranslate(layout, 49, 3, 0, 0, 0, &state, 1, &length, &output) == -50 &&
           length == 0 && state == 12 && output == 0xabcd;
}

static int checks_call_contract(const void* snapshot)
{
    unsigned long length = 1UL << 32;
    unsigned short output = 0xabcd;
    unsigned state = 12;
    if (UCKeyTranslate(snapshot, 49, 4, 0, 0, 0, &state, 1, &length, &output) != -50 ||
        length != 0 || state != 12 || output != 0xabcd)
    {
        return 0;
    }

    length = 1UL << 32;
    if (UCKeyTranslate(snapshot, 49, 3, 0, 0, 0, &state, 0, &length, &output) != -25340 ||
        length != 0 || output != 0xabcd)
    {
        return 0;
    }

    state = 12;
    return UCKeyTranslate(snapshot, 49, 2, 0, 0, 0, &state, 1, &length, &output) == 0 &&
           length == 1 && state == 12 && output == ' ';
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
        return rejects_layout(0) ? 0 : 4;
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
    const unsigned char foreign[] = {0};
    const unsigned expected = argc == 2 ? (unsigned char)argv[1][0] : 0;
    const int valid =
        LMGetKbdType() == 0 &&
        [kTISNotifySelectedKeyboardInputSourceChanged isEqualToString:notice] &&
        property == TISGetInputSourceProperty(retained, kTISPropertyUnicodeKeyLayoutData) &&
        !TISGetInputSourceProperty(retained, notice) && !TISGetInputSourceProperty(retained, 0) &&
        !TISGetInputSourceProperty(0, key) && bytes && character(bytes, length, 49, 0) == ' ' &&
        character(bytes, length, 49, 2) == ' ' && character(bytes, length, 49, 8) == 0xfffe &&
        translates(bytes, 49, 0, ' ') && translates(bytes, 49, 0x100, ' ') &&
        translates(bytes, 49, 8, 0xfffe) && translates(bytes, 0xffff, 0, 0xfffe) &&
        checks_call_contract(bytes) && rejects_layout(foreign) && rejects_layout(bytes + 1) &&
        (argc != 2 ||
         (character(bytes, length, 16, 0) == expected &&
          character(bytes, length, 16, 2) == (expected & ~0x20U) &&
          character(bytes, length, 16, 4) == (expected & ~0x20U) &&
          character(bytes, length, 16, 6) == expected && translates(bytes, 16, 0, expected) &&
          translates(bytes, 16, 2, expected & ~0x20U) &&
          translates(bytes, 16, 4, expected & ~0x20U) && translates(bytes, 16, 6, expected)));
    if (!valid)
    {
        CFRelease(retained);
        return 3;
    }

    const void* second = TISCopyCurrentKeyboardLayoutInputSource();
    const unsigned char* secondBytes =
        CFDataGetBytePtr(TISGetInputSourceProperty(second, kTISPropertyUnicodeKeyLayoutData));
    const void* ownedData = CFRetain(property);
    CFRelease(retained);
    const int dataStillAlive = translates(bytes, 49, 0, ' ');
    const unsigned long address = (unsigned long)bytes;
    CFRelease(ownedData);
    const int result = dataStillAlive && rejects_layout((const void*)address) &&
                       translates(secondBytes, 49, 0, ' ');
    if (second)
    {
        CFRelease(second);
    }
    return result ? 0 : 3;
}
