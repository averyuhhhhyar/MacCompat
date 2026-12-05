// SPDX-License-Identifier: GPL-3.0-or-later
// Lets GNUstep's nib classes read NIBArchive files, the format ibtool writes
// for macOS 10.13 and later. Such a file holds the objects and keys of a
// keyed-archive nib in another container, so a coder that answers
// NSKeyedUnarchiver's questions from the parsed file is enough for GNUstep's
// -initWithCoder: methods and NSIBObjectData to do the rest.
#import <logic_compat/appkit/gnustep_support.h>

#import <AppKit/AppKit.h>
#import <GNUstepGUI/GSModelLoaderFactory.h>
#import <GNUstepGUI/GSNibLoading.h>

static LogicCompatNibParse parse_archive;
static LogicCompatNibRelease release_archive;

enum
{
    undecoded,
    decoding,
    decoded
};

// An object graph deeper than this is refused rather than risking the stack.
static const unsigned maximum_depth = 512;

static NSString* text(LogicCompatNibText source)
{
    return [[[NSString alloc] initWithBytes:source.bytes
                                     length:source.length
                                   encoding:NSUTF8StringEncoding] autorelease];
}

static const LogicCompatNibValue* find(const LogicCompatNibObject* object, NSString* key)
{
    const char* const name = [key UTF8String];
    if (name == NULL)
    {
        return NULL;
    }
    const size_t length = strlen(name);
    for (size_t index = 0; index < object->value_count; ++index)
    {
        const LogicCompatNibValue* const value = &object->values[index];
        if (value->key.length == length && memcmp(value->key.bytes, name, length) == 0)
        {
            return value;
        }
    }
    return NULL;
}

static BOOL is_integer(const LogicCompatNibValue* value)
{
    return value->type <= LogicCompatNibTrue;
}

static BOOL is_real(const LogicCompatNibValue* value)
{
    return value->type == LogicCompatNibFloat || value->type == LogicCompatNibDouble;
}

static void invalid(NSString* format, ...) NS_FORMAT_FUNCTION(1, 2) __attribute__((noreturn));
static void invalid(NSString* format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    NSString* const reason = [[[NSString alloc] initWithFormat:format
                                                     arguments:arguments] autorelease];
    va_end(arguments);
    [NSException raise:NSInvalidUnarchiveOperationException format:@"%@", reason];
    abort();
}

@interface LogicCompatNibCoder : NSKeyedUnarchiver
{
    LogicCompatNibArchive _nib;
    // One owning reference per decoded object, as NSKeyedUnarchiver keeps.
    id* _objects;
    unsigned char* _states;
    // The object whose keys are being read.
    size_t _current;
    unsigned _depth;
    NSMutableSet* _reported;
}
// Takes over the archive.
- (instancetype)initWithArchive:(LogicCompatNibArchive)archive;
@end

@implementation LogicCompatNibCoder

- (instancetype)initWithArchive:(LogicCompatNibArchive)archive
{
    // NSKeyedUnarchiver's initializers need a property-list archive. Its own
    // storage stays empty, and every method that reads it is overridden here.
    _nib = archive;
    _objects = calloc(archive.object_count, sizeof(id));
    _states = calloc(archive.object_count, 1);
    _reported = [NSMutableSet new];
    if (_objects == NULL || _states == NULL)
    {
        [self release];
        return nil;
    }
    return self;
}

- (void)dealloc
{
    if (_objects != NULL)
    {
        for (size_t index = 0; index < _nib.object_count; ++index)
        {
            [_objects[index] release];
        }
    }
    free(_objects);
    free(_states);
    [_reported release];
    release_archive(&_nib);
    [super dealloc];
}

- (void)store:(id)object atIndex:(size_t)index
{
    id const previous = _objects[index];
    _objects[index] = [object retain];
    [previous release];
}

- (Class)classNamed:(NSString*)name
{
    Class found = [self classForClassName:name];
    if (found == Nil)
    {
        found = [[self class] classForClassName:name];
    }
    return found != Nil ? found : NSClassFromString(name);
}

- (Class)classForObject:(const LogicCompatNibObject*)object named:(NSString*)name
{
    Class found = [self classNamed:name];
    for (size_t index = 0; found == Nil && index < object->fallback_count; ++index)
    {
        found = [self classNamed:text(object->fallback_class_names[index])];
    }
    if (found == Nil)
    {
        found = [[self delegate] unarchiver:self
              cannotDecodeObjectOfClassName:name
                            originalClasses:[NSArray arrayWithObject:name]];
    }
    if (found == Nil && ![_reported containsObject:name])
    {
        [_reported addObject:name];
        NSLog(@"nib: class %@ does not exist here; its objects are left out", name);
    }
    return found;
}

// Foundation values and collections are written in NIBArchive's own form,
// which their -initWithCoder: methods do not read. Returns NO for any other
// class.
- (BOOL)decodeFoundationObject:(const LogicCompatNibObject*)object
                         named:(NSString*)name
                       atIndex:(size_t)index
{
    const LogicCompatNibValue* const bytes = find(object, @"NS.bytes");
    const BOOL has_bytes = bytes != NULL && bytes->type == LogicCompatNibData;
    const LogicCompatNibValue* const inlined = find(object, @"NSInlinedValue");
    id created = nil;
    if ([name isEqualToString:@"NSString"] || [name isEqualToString:@"NSMutableString"] ||
        [name isEqualToString:@"NSLocalizableString"])
    {
        // A localizable string also names its key in the nib's strings table;
        // only the development-language text stored with it is used.
        Class const kind =
            [name isEqualToString:@"NSMutableString"] ? [NSMutableString class] : [NSString class];
        created = has_bytes ? [[kind alloc] initWithBytes:bytes->data
                                                   length:bytes->data_length
                                                 encoding:NSUTF8StringEncoding]
                            : nil;
        if (created == nil)
        {
            invalid(@"object %zu: a string without UTF-8 text", index);
        }
    }
    else if ([name isEqualToString:@"NSData"] || [name isEqualToString:@"NSMutableData"])
    {
        if (!has_bytes)
        {
            invalid(@"object %zu: data without bytes", index);
        }
        Class const kind =
            [name isEqualToString:@"NSData"] ? [NSData class] : [NSMutableData class];
        created = [[kind alloc] initWithBytes:bytes->data length:bytes->data_length];
    }
    else if ([name isEqualToString:@"NSNumber"])
    {
        const LogicCompatNibValue* const value = object->value_count == 1 ? object->values : NULL;
        if (value != NULL && is_real(value))
        {
            created = [[NSNumber alloc] initWithDouble:value->real];
        }
        else if (value != NULL && value->type <= LogicCompatNibInt64)
        {
            created = [[NSNumber alloc] initWithLongLong:value->integer];
        }
        else if (value != NULL && is_integer(value))
        {
            created = [[NSNumber alloc] initWithBool:value->integer != 0];
        }
        else
        {
            invalid(@"object %zu: a number without one numeric value", index);
        }
    }
    else if ([name isEqualToString:@"NSValue"])
    {
        // Only sizes have been seen in real archives; points and rectangles
        // are assumed to follow the keyed-archive names in the same way.
        NSString* description;
        if ((description = [self decodeObjectForKey:@"NS.sizeval"]) != nil)
        {
            created = [[NSValue valueWithSize:NSSizeFromString(description)] retain];
        }
        else if ((description = [self decodeObjectForKey:@"NS.pointval"]) != nil)
        {
            created = [[NSValue valueWithPoint:NSPointFromString(description)] retain];
        }
        else if ((description = [self decodeObjectForKey:@"NS.rectval"]) != nil)
        {
            created = [[NSValue valueWithRect:NSRectFromString(description)] retain];
        }
        else
        {
            invalid(@"object %zu: an NSValue of an unsupported kind", index);
        }
    }
    else if (inlined != NULL && inlined->type == LogicCompatNibTrue)
    {
        const BOOL array =
            [name isEqualToString:@"NSArray"] || [name isEqualToString:@"NSMutableArray"];
        const BOOL set = [name isEqualToString:@"NSSet"] || [name isEqualToString:@"NSMutableSet"];
        const BOOL dictionary =
            [name isEqualToString:@"NSDictionary"] || [name isEqualToString:@"NSMutableDictionary"];
        if (!array && !set && !dictionary)
        {
            return NO;
        }
        // The mutable kind also stands in for the immutable one, so that the
        // collection exists before elements that refer back to it are decoded.
        created = array ? [NSMutableArray new]
                  : set ? [NSMutableSet new]
                        : [NSMutableDictionary new];
        [self store:created atIndex:index];
        // The table now owns the collection, also if an element fails.
        [created release];
        id key = nil;
        BOOL expects_value = NO;
        for (size_t element = 0; element < object->value_count; ++element)
        {
            const LogicCompatNibValue* const value = &object->values[element];
            if (value->type != LogicCompatNibObjectReference ||
                value->key.length != strlen("UINibEncoderEmptyKey") ||
                memcmp(value->key.bytes, "UINibEncoderEmptyKey", value->key.length) != 0)
            {
                continue;
            }
            id const member = [self objectAtIndex:(size_t)value->integer];
            if (member == nil)
            {
                // The object-data tables use parallel arrays. Skipping an
                // entry could associate every following key with the wrong object.
                invalid(@"object %zu: missing collection member %lld", index, value->integer);
            }
            if (!dictionary)
            {
                [created addObject:member];
            }
            else if (!expects_value)
            {
                key = member;
                expects_value = YES;
            }
            else
            {
                [created setObject:member forKey:key];
                expects_value = NO;
            }
        }
        if (expects_value)
        {
            invalid(@"object %zu: missing dictionary value", index);
        }
        return YES;
    }
    else
    {
        return NO;
    }
    [self store:created atIndex:index];
    [created release];
    return YES;
}

// ibtool writes an object of a custom class that is created with -init, not
// decoded, as a class swapper carrying this flag. GNUstep's NSClassSwapper
// would send it -initWithCoder:.
- (BOOL)decodePlainObject:(const LogicCompatNibObject*)object
                    named:(NSString*)name
                  atIndex:(size_t)index
{
    const LogicCompatNibValue* const plain = find(object, @"NSInitializeWithInit");
    if (![name isEqualToString:@"NSClassSwapper"] || plain == NULL || !is_integer(plain) ||
        plain->integer == 0)
    {
        return NO;
    }
    NSString* const class_name = [self decodeObjectForKey:@"NSClassName"];
    NSString* const original_name = [self decodeObjectForKey:@"NSOriginalClassName"];
    Class const wanted = class_name != nil ? NSClassFromString(class_name) : Nil;
    Class const original = original_name != nil ? NSClassFromString(original_name) : Nil;
    if (wanted == Nil || original == Nil || ![wanted isSubclassOfClass:original])
    {
        invalid(@"cannot substitute %@ for %@", class_name, original_name);
    }
    id const created = [[wanted alloc] init];
    [self store:created atIndex:index];
    [created release];
    return YES;
}

// The sequence of -[NSKeyedUnarchiver _decodeObject:] in gnustep-base.
- (void)decodeCodedObject:(const LogicCompatNibObject*)object
                    named:(NSString*)name
                  atIndex:(size_t)index
{
    Class const kind = [self classForObject:object named:name];
    if (kind == Nil)
    {
        return;
    }
    if (![kind instancesRespondToSelector:@selector(initWithCoder:)])
    {
        if (![_reported containsObject:name])
        {
            [_reported addObject:name];
            NSLog(@"nib: class %@ cannot be decoded here; its objects are left out", name);
        }
        return;
    }
    id created = [kind allocWithZone:NSDefaultMallocZone()];
    // Stored first so that decoding can refer back to the object.
    [self store:created atIndex:index];
    id replacement;
    @try
    {
        replacement = [created initWithCoder:self];
    }
    @catch (NSException* exception)
    {
        // The table keeps the partly decoded object until the coder goes.
        [created release];
        @throw;
    }
    if (replacement != created)
    {
        // -initWithCoder: released the original when it returned another.
        [[self delegate] unarchiver:self willReplaceObject:created withObject:replacement];
        [self store:replacement atIndex:index];
        created = replacement;
    }
    [created release];
    replacement = [created awakeAfterUsingCoder:self];
    if (replacement != created)
    {
        [[self delegate] unarchiver:self willReplaceObject:created withObject:replacement];
        [self store:replacement atIndex:index];
        created = replacement;
    }
    id const delegate = [self delegate];
    if (delegate != nil)
    {
        replacement = [delegate unarchiver:self didDecodeObject:created];
        if (replacement != nil && replacement != created)
        {
            [delegate unarchiver:self willReplaceObject:created withObject:replacement];
            [self store:replacement atIndex:index];
            created = replacement;
        }
    }
    if ([created isKindOfClass:[NSCustomObject class]])
    {
        // Assumed from macOS's "Unknown class in Interface Builder file"
        // console message, after which the nib still loads.
        NSString* const custom = [created className];
        if (custom != nil && NSClassFromString(custom) == Nil)
        {
            NSLog(@"nib: unknown class %@ in the nib; using NSObject", custom);
            [created setClassName:@"NSObject"];
        }
    }
}

- (id)objectAtIndex:(size_t)index
{
    if (_states[index] != undecoded)
    {
        return _objects[index];
    }
    if (_depth >= maximum_depth)
    {
        invalid(@"objects are nested more than %u deep", maximum_depth);
    }
    const LogicCompatNibObject* const object = &_nib.objects[index];
    NSString* const name = text(object->class_name);
    if (name == nil)
    {
        invalid(@"object %zu: class name is not UTF-8", index);
    }
    const size_t outer = _current;
    _current = index;
    _states[index] = decoding;
    ++_depth;
    if (![self decodeFoundationObject:object named:name atIndex:index] &&
        ![self decodePlainObject:object named:name atIndex:index])
    {
        [self decodeCodedObject:object named:name atIndex:index];
    }
    --_depth;
    _current = outer;
    _states[index] = decoded;
    return _objects[index];
}

- (const LogicCompatNibValue*)valueForCodedKey:(NSString*)key
{
    return find(&_nib.objects[_current], key);
}

- (BOOL)allowsKeyedCoding
{
    return YES;
}

- (BOOL)containsValueForKey:(NSString*)key
{
    return [self valueForCodedKey:key] != NULL;
}

- (BOOL)_containsRawKey:(NSString*)key
{
    return [self containsValueForKey:key];
}

- (id)decodeObjectForKey:(NSString*)key
{
    const LogicCompatNibValue* const value = [self valueForCodedKey:key];
    if (value == NULL || value->type == LogicCompatNibNull)
    {
        return nil;
    }
    if (value->type == LogicCompatNibObjectReference)
    {
        return [self objectAtIndex:(size_t)value->integer];
    }
    if (value->type == LogicCompatNibData)
    {
        return [NSData dataWithBytes:value->data length:value->data_length];
    }
    if (is_real(value))
    {
        return [NSNumber numberWithDouble:value->real];
    }
    return value->type <= LogicCompatNibInt64 ? [NSNumber numberWithLongLong:value->integer]
                                              : [NSNumber numberWithBool:value->integer != 0];
}

- (void)setRequiresSecureCoding:(BOOL)required
{
    if (required)
    {
        invalid(@"secure decoding is unavailable for NIBArchive");
    }
}

- (id)_decodeArrayOfObjectsForKey:(NSString*)key
{
    id const array = [self decodeObjectForKey:key];
    return [array isKindOfClass:[NSArray class]] ? array : nil;
}

- (id)_decodePropertyListForKey:(NSString*)key
{
    return [self decodeObjectForKey:key];
}

- (int64_t)decodeInt64ForKey:(NSString*)key
{
    const LogicCompatNibValue* const value = [self valueForCodedKey:key];
    if (value == NULL)
    {
        return 0;
    }
    if (is_integer(value))
    {
        return value->integer;
    }
    return is_real(value) && value->real > -0x1p63 && value->real < 0x1p63 ? (int64_t)value->real
                                                                           : 0;
}

- (int)decodeIntForKey:(NSString*)key
{
    const int64_t wide = [self decodeInt64ForKey:key];
    if (wide < INT_MIN || wide > INT_MAX)
    {
        [NSException raise:NSRangeException
                    format:@"value %lld for key %@ does not fit an int", (long long)wide, key];
    }
    return (int)wide;
}

- (int32_t)decodeInt32ForKey:(NSString*)key
{
    return [self decodeIntForKey:key];
}

- (NSInteger)decodeIntegerForKey:(NSString*)key
{
    return (NSInteger)[self decodeInt64ForKey:key];
}

- (BOOL)decodeBoolForKey:(NSString*)key
{
    const LogicCompatNibValue* const value = [self valueForCodedKey:key];
    return value != NULL && is_integer(value) && value->integer != 0;
}

- (double)decodeDoubleForKey:(NSString*)key
{
    const LogicCompatNibValue* const value = [self valueForCodedKey:key];
    if (value == NULL)
    {
        return 0;
    }
    return is_real(value) ? value->real : is_integer(value) ? (double)value->integer : 0;
}

- (float)decodeFloatForKey:(NSString*)key
{
    return (float)[self decodeDoubleForKey:key];
}

- (const uint8_t*)decodeBytesForKey:(NSString*)key returnedLength:(NSUInteger*)length
{
    const LogicCompatNibValue* const value = [self valueForCodedKey:key];
    const BOOL found = value != NULL && value->type == LogicCompatNibData;
    if (length != NULL)
    {
        *length = found ? value->data_length : 0;
    }
    return found ? value->data : NULL;
}

- (BOOL)replaceObject:(id)old withObject:(id)replacement
{
    for (size_t index = 0; index < _nib.object_count; ++index)
    {
        if (_objects[index] == old && _states[index] != undecoded)
        {
            [self store:replacement atIndex:index];
            return YES;
        }
    }
    return NO;
}

- (id)decodeObject
{
    invalid(@"a NIBArchive has no unkeyed values");
}

- (void)decodeValueOfObjCType:(const char*)type at:(void*)address
{
    (void)type;
    (void)address;
    invalid(@"a NIBArchive has no unkeyed values");
}

- (void)decodeArrayOfObjCType:(const char*)type count:(NSUInteger)count at:(void*)address
{
    (void)type;
    (void)count;
    (void)address;
    invalid(@"a NIBArchive has no unkeyed values");
}

- (NSString*)description
{
    return [NSString stringWithFormat:@"<LogicCompatNibCoder: %zu objects>", _nib.object_count];
}

@end

@interface GSNibLoader : GSModelLoader
@end

// Replaces GNUstep's loader for the "nib" type, adding the NIBArchive format.
@interface LogicCompatNibLoader : GSNibLoader
@end

static BOOL is_nib_archive(NSData* data)
{
    static const char magic[] = "NIBArchive";
    return [data length] >= strlen(magic) && memcmp([data bytes], magic, strlen(magic)) == 0;
}

@implementation LogicCompatNibLoader

+ (BOOL)canReadData:(NSData*)data
{
    return is_nib_archive(data) || [super canReadData:data];
}

// ibtool can write a nib as a directory with one archive per deployment
// target, named keyedobjects-<version>.nib. Which one macOS picks has not
// been observed; the newest is used.
- (NSData*)dataForFile:(NSString*)path
{
    NSString* newest = nil;
    NSInteger newest_version = -1;
    for (NSString* name in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:path
                                                                               error:NULL])
    {
        NSScanner* const scanner = [NSScanner scannerWithString:name];
        NSInteger version = 0;
        if ([scanner scanString:@"keyedobjects-" intoString:NULL] &&
            [scanner scanInteger:&version] && [scanner scanString:@".nib" intoString:NULL] &&
            [scanner isAtEnd] && version > newest_version)
        {
            newest = name;
            newest_version = version;
        }
    }
    return newest != nil
               ? [NSData dataWithContentsOfFile:[path stringByAppendingPathComponent:newest]]
               : [super dataForFile:path];
}

- (BOOL)loadModelData:(NSData*)data externalNameTable:(NSDictionary*)context withZone:(NSZone*)zone
{
    if (!is_nib_archive(data))
    {
        return [super loadModelData:data externalNameTable:context withZone:zone];
    }
    LogicCompatNibArchive archive;
    char error[256];
    if (parse_archive == NULL ||
        !parse_archive([data bytes], [data length], &archive, error, sizeof(error)))
    {
        NSLog(@"nib: %s", parse_archive != NULL ? error : "no NIBArchive parser is installed");
        return NO;
    }
    BOOL loaded = NO;
    NSAutoreleasePool* const pool = [NSAutoreleasePool new];
    LogicCompatNibCoder* const coder = [[LogicCompatNibCoder alloc] initWithArchive:archive];
    @try
    {
        id const container = [coder decodeObjectForKey:@"IB.objectdata"];
        if ([container isKindOfClass:[NSIBObjectData class]])
        {
            [container awakeWithContext:context];
            loaded = YES;
        }
        else
        {
            NSLog(@"nib: the archive has no NSIBObjectData");
        }
    }
    @catch (NSException* exception)
    {
        NSLog(@"nib: %@: %@", [exception name], [exception reason]);
    }
    [coder release];
    [pool release];
    return loaded;
}

@end

void logic_compat_appkit_set_nib_parser(LogicCompatNibParse parse, LogicCompatNibRelease release)
{
    parse_archive = parse;
    release_archive = release;
    [GSModelLoaderFactory registerModelLoaderClass:[LogicCompatNibLoader class]];
}

bool logic_compat_appkit_load_nib(const char* path, void* owner)
{
    static NSMutableArray* top_level;
    @autoreleasepool
    {
        if (top_level == nil)
        {
            top_level = [NSMutableArray new];
        }
        NSDictionary* const table =
            [NSDictionary dictionaryWithObjectsAndKeys:(id)owner, NSNibOwner, top_level,
                                                       NSNibTopLevelObjects, nil];
        @try
        {
            return [NSBundle loadNibFile:[NSString stringWithUTF8String:path]
                       externalNameTable:table
                                withZone:NSDefaultMallocZone()];
        }
        @catch (NSException* exception)
        {
            NSLog(@"nib %s: %@: %@", path, [exception name], [exception reason]);
            return false;
        }
    }
}
