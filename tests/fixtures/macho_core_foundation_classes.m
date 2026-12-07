// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)alloc;
+ (Class)class;
- (instancetype)init;
- (signed char)isKindOfClass:(Class)classObject;
@end

typedef struct
{
    unsigned long state;
    __unsafe_unretained id* itemsPtr;
    unsigned long* mutationsPtr;
    unsigned long extra[5];
} EnumerationState;

@interface NSArray : NSObject
+ (instancetype)arrayWithObjects:(const id[])objects count:(unsigned long)count;
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
- (unsigned long)countByEnumeratingWithState:(EnumerationState*)state
                                     objects:(__unsafe_unretained id[])buffer
                                       count:(unsigned long)count;
@end

@interface NSMutableArray : NSArray
- (void)addObject:(id)object;
- (void)removeLastObject;
@end

@interface NSDictionary : NSObject
- (unsigned long)count;
@end

@interface NSData : NSObject
@end
@interface NSDate : NSObject
@end
@interface NSException : NSObject
@end
@class NSString;
@interface NSInputStream : NSObject
+ (instancetype)inputStreamWithFileAtPath:(NSString*)path;
- (void)open;
- (void)close;
- (unsigned long)streamStatus;
- (id)streamError;
- (long)read:(unsigned char*)buffer maxLength:(unsigned long)length;
@end
@interface NSInvocation : NSObject
@end
@interface NSLocale : NSObject
@end
@interface NSMutableDictionary : NSDictionary
@end
@interface NSSet : NSObject
@end
@interface NSMutableSet : NSSet
@end
@interface NSURL : NSObject
@end
@interface NSUserDefaults : NSObject
@end
@interface NSString : NSObject
- (signed char)isEqualToString:(NSString*)string;
@end
@interface NSProcessInfo : NSObject
+ (instancetype)processInfo;
- (NSArray*)arguments;
@end
extern int* _NSGetArgc(void);
extern char*** _NSGetArgv(void);
@interface NSNumber : NSObject
+ (instancetype)numberWithBool:(signed char)value;
@end

extern Class objc_lookUpClass(const char* name);
extern NSArray* const __NSArray0__;
extern NSDictionary* const __NSDictionary0__;
extern NSString* const kCFBundleIdentifierKey;
extern NSString* const kCFBundleNameKey;
extern NSString* const kCFBundleVersionKey;
extern unsigned char CFBooleanGetValue(const void* value);
extern long CFArrayGetCount(const void* array);
extern const void* CFArrayGetValueAtIndex(const void* array, long index);
extern unsigned int CFStringConvertIANACharSetNameToEncoding(const void* name);
extern unsigned long CFStringConvertEncodingToNSStringEncoding(unsigned int encoding);

@interface NSData (Fixture)
+ (instancetype)dataWithBytes:(const void*)bytes length:(unsigned long)length;
@end
@interface NSString (Fixture)
+ (instancetype)alloc;
+ (instancetype)stringWithUTF8String:(const char*)text;
- (instancetype)initWithData:(NSData*)data encoding:(unsigned long)encoding;
- (unsigned long)length;
- (unsigned short)characterAtIndex:(unsigned long)index;
@end

// The steps Sparkle takes to decode plain-text release notes.
static unsigned short decoded_character(NSString* charset, const char* bytes, unsigned long length)
{
    const unsigned int encoding =
        CFStringConvertIANACharSetNameToEncoding((__bridge const void*)charset);
    if (encoding == 0xFFFFFFFFU)
    {
        return 0xFFFF;
    }
    NSString* text =
        [[NSString alloc] initWithData:[NSData dataWithBytes:bytes length:length]
                              encoding:CFStringConvertEncodingToNSStringEncoding(encoding)];
    return [text length] == 1 ? [text characterAtIndex:0] : 0xFFFE;
}

static int check_string_encodings(void)
{
    if (CFStringConvertIANACharSetNameToEncoding((__bridge const void*)@"UTF-8") != 0x08000100 ||
        CFStringConvertIANACharSetNameToEncoding((__bridge const void*)@"x-unknown") !=
            0xFFFFFFFFU ||
        CFStringConvertIANACharSetNameToEncoding((__bridge const void*)[NSArray class]) !=
            0xFFFFFFFFU ||
        CFStringConvertIANACharSetNameToEncoding(0) != 0xFFFFFFFFU ||
        CFStringConvertEncodingToNSStringEncoding(0x08000100) != 4 ||
        CFStringConvertEncodingToNSStringEncoding(0x020F) != 0x8000020FUL)
    {
        return 0;
    }
    return decoded_character(@"utf-8", "\xE2\x82\xAC", 3) == 0x20AC &&
           decoded_character(@"ISO-8859-1", "\xE9", 1) == 0x00E9 &&
           decoded_character(@"windows-1252", "\x80", 1) == 0x20AC &&
           decoded_character(@"iso-8859-15", "\xA4", 1) == 0x20AC &&
           decoded_character(@"us-ascii", "A", 1) == 'A' &&
           decoded_character(@"latin1", "A", 1) == 0xFFFF;
}

static int initialized;
static int deallocated_elements;

@interface BorrowedArrayElement : NSObject
@end

@implementation BorrowedArrayElement
- (void)dealloc
{
    ++deallocated_elements;
}
@end

static int check_array_reads(void)
{
    @autoreleasepool
    {
        __attribute__((objc_precise_lifetime)) NSMutableArray* values =
            [NSMutableArray arrayWithObjects:0 count:0];
        const void* array = (__bridge const void*)values;
        if (CFArrayGetCount(array) != 0 || CFArrayGetCount((__bridge const void*)__NSArray0__) != 0)
        {
            return 0;
        }

        BorrowedArrayElement* element = [[BorrowedArrayElement alloc] init];
        [values addObject:element];
        [values addObject:__NSDictionary0__];
        if (CFArrayGetCount(array) != 2 ||
            CFArrayGetValueAtIndex(array, 0) != (__bridge const void*)element ||
            CFArrayGetValueAtIndex(array, 1) != (__bridge const void*)__NSDictionary0__)
        {
            return 0;
        }
        element = 0;
        if (deallocated_elements != 0)
        {
            return 0;
        }
        [values removeLastObject];
        if (CFArrayGetCount(array) != 1)
        {
            return 0;
        }
        [values removeLastObject];
        if (CFArrayGetCount(array) != 0)
        {
            return 0;
        }
    }
    return deallocated_elements == 1;
}

static int check_file_stream(const char* path, const char* missing_path)
{
    enum
    {
        not_open = 0,
        open = 2,
        at_end = 5,
        closed = 6,
        error = 7
    };
    NSInputStream* stream =
        [NSInputStream inputStreamWithFileAtPath:[NSString stringWithUTF8String:path]];
    if (!stream || ![stream isKindOfClass:[NSInputStream class]] ||
        [stream streamStatus] != not_open)
    {
        return 0;
    }
    [stream open];
    unsigned char buffer[3] = {0};
    if ([stream streamStatus] != open || [stream read:buffer maxLength:2] != 2 ||
        buffer[0] != 'a' || buffer[1] != 0 || [stream read:buffer maxLength:3] != 1 ||
        buffer[0] != 'b' || [stream read:buffer maxLength:3] != 0 ||
        [stream streamStatus] != at_end)
    {
        return 0;
    }
    [stream close];
    NSInputStream* missing =
        [NSInputStream inputStreamWithFileAtPath:[NSString stringWithUTF8String:missing_path]];
    [missing open];
    return [stream streamStatus] == closed && [missing streamStatus] == error &&
           [missing streamError] != 0;
}

static int check_process_arguments(int argc, const char** argv)
{
    NSProcessInfo* process = [(id)objc_lookUpClass("NSProcessInfo") processInfo];
    NSArray* args = [process arguments];
    if (!args || [args count] != (unsigned long)argc)
    {
        return 0;
    }
    EnumerationState state = {0};
    __unsafe_unretained id buffer[16];
    unsigned long index = 0;
    unsigned long batch;
    while ((batch = [args countByEnumeratingWithState:&state objects:buffer count:16]) != 0)
    {
        if (!state.itemsPtr || (unsigned long)state.itemsPtr % _Alignof(id) != 0 ||
            batch > (unsigned long)argc - index)
        {
            return 0;
        }
        for (unsigned long i = 0; i < batch; ++i, ++index)
        {
            NSString* item = state.itemsPtr[i];
            if (item != [args objectAtIndex:index] ||
                ![item isEqualToString:[NSString stringWithUTF8String:argv[index]]])
            {
                return 0;
            }
        }
    }
    return index == (unsigned long)argc;
}

__attribute__((constructor)) static void check_empty_collections(void)
{
    initialized = [__NSArray0__ isKindOfClass:[NSArray class]] && [__NSArray0__ count] == 0 &&
                  [__NSDictionary0__ isKindOfClass:[NSDictionary class]] &&
                  [__NSDictionary0__ count] == 0;
}

int main(int argc, const char** argv)
{
    if (!initialized)
    {
        return 1;
    }
    const struct
    {
        Class cls;
        const char* name;
    } classes[] = {
        {[NSArray class], "NSArray"},
        {[NSData class], "NSData"},
        {[NSDate class], "NSDate"},
        {[NSDictionary class], "NSDictionary"},
        {[NSException class], "NSException"},
        {[NSInputStream class], "NSInputStream"},
        {[NSInvocation class], "NSInvocation"},
        {[NSLocale class], "NSLocale"},
        {[NSMutableArray class], "NSMutableArray"},
        {[NSMutableDictionary class], "NSMutableDictionary"},
        {[NSMutableSet class], "NSMutableSet"},
        {[NSSet class], "NSSet"},
        {[NSURL class], "NSURL"},
        {[NSUserDefaults class], "NSUserDefaults"},
    };
    for (unsigned i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i)
    {
        if (!classes[i].cls || classes[i].cls != objc_lookUpClass(classes[i].name))
        {
            return 2;
        }
    }
    @autoreleasepool
    {
        NSDictionary* empty = __NSDictionary0__;
        NSArray* array = [NSArray arrayWithObjects:&empty count:1];
        NSMutableArray* mutable = [NSMutableArray arrayWithObjects:&empty count:1];
        [mutable addObject:__NSArray0__];
        if ([array count] != 1 || [array objectAtIndex:0] != empty || [mutable count] != 2 ||
            [mutable objectAtIndex:1] != __NSArray0__ || [__NSArray0__ count] != 0)
        {
            return 3;
        }
        if (![kCFBundleIdentifierKey isEqualToString:@"CFBundleIdentifier"] ||
            ![kCFBundleNameKey isEqualToString:@"CFBundleName"] ||
            ![kCFBundleVersionKey isEqualToString:@"CFBundleVersion"] ||
            !CFBooleanGetValue((__bridge const void*)[NSNumber numberWithBool:1]) ||
            CFBooleanGetValue((__bridge const void*)[NSNumber numberWithBool:0]))
        {
            return 4;
        }
        if (!check_string_encodings())
        {
            return 5;
        }
        if (argc != 3 || !check_file_stream(argv[1], argv[2]))
        {
            return 6;
        }
        if (!check_array_reads())
        {
            return 7;
        }
        if (*_NSGetArgc() != argc || (const void*)*_NSGetArgv() != argv ||
            !check_process_arguments(argc, argv))
        {
            return 8;
        }
    }
    return 0;
}
