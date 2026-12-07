// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
+ (Class)class;
- (signed char)isKindOfClass:(Class)classObject;
@end

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)bytes;
- (NSString*)stringByAppendingPathComponent:(NSString*)component;
- (signed char)isEqualToString:(NSString*)other;
@end

@interface NSDictionary : NSObject
- (id)objectForKey:(NSString*)key;
- (unsigned long)count;
@end

@interface NSMutableDictionary : NSDictionary
@end

@interface NSArray : NSObject
- (id)objectAtIndex:(unsigned long)index;
@end

@interface NSURL : NSObject
+ (instancetype)fileURLWithPath:(NSString*)path;
+ (instancetype)URLWithString:(NSString*)string;
@end

@interface NSFileManager : NSObject
+ (instancetype)defaultManager;
- (signed char)moveItemAtPath:(NSString*)source toPath:(NSString*)destination error:(id*)error;
@end

extern const void* CFBundleCopyInfoDictionaryInDirectory(const void* url);
extern void CFRelease(const void* object);
extern NSString* const kCFBundleExecutableKey;
extern NSString* const kCFBundleVersionKey;

static NSDictionary* read_bundle(NSString* root, NSString* name)
{
    NSURL* url = [NSURL fileURLWithPath:[root stringByAppendingPathComponent:name]];
    return (__bridge_transfer NSDictionary*)CFBundleCopyInfoDictionaryInDirectory(
        (__bridge const void*)url);
}

static signed char has_version(NSDictionary* dictionary, NSString* version)
{
    return [[dictionary objectForKey:kCFBundleVersionKey] isEqualToString:version];
}

static int verify_fresh_snapshot(NSString* root)
{
    NSString* path = [root stringByAppendingPathComponent:@"Example.app"];
    NSURL* url = [NSURL fileURLWithPath:path];
    const void* owned;
    @autoreleasepool
    {
        owned = CFBundleCopyInfoDictionaryInDirectory((__bridge const void*)url);
    }
    NSDictionary* before = (__bridge NSDictionary*)owned;
    if (!has_version(before, @"first") || [before isKindOfClass:[NSMutableDictionary class]] ||
        ![[before objectForKey:kCFBundleExecutableKey] isEqualToString:@"Test Binary"] ||
        ![[[before objectForKey:@"Nested"] objectAtIndex:0] isEqualToString:@"café & strings"])
    {
        if (owned)
        {
            CFRelease(owned);
        }
        return 1;
    }

    NSFileManager* files = [NSFileManager defaultManager];
    if (![files moveItemAtPath:path
                        toPath:[root stringByAppendingPathComponent:@"Old.app"]
                         error:0] ||
        ![files moveItemAtPath:[root stringByAppendingPathComponent:@"Replacement.app"]
                        toPath:path
                         error:0])
    {
        CFRelease(owned);
        return 2;
    }
    NSDictionary* after = (__bridge_transfer NSDictionary*)CFBundleCopyInfoDictionaryInDirectory(
        (__bridge const void*)url);
    const int fresh = has_version(after, @"replacement") && has_version(before, @"first") &&
                      ![after objectForKey:kCFBundleExecutableKey];
    CFRelease(owned);
    return fresh ? 0 : 3;
}

int main(int argc, const char* argv[])
{
    if (argc != 2)
    {
        return 4;
    }
    NSString* root = [NSString stringWithUTF8String:argv[1]];
    const int result = verify_fresh_snapshot(root);
    if (result)
    {
        return result;
    }

    if (!has_version(read_bundle(root, @"Flat.bundle"), @"flat") ||
        !has_version(read_bundle(root, @"Example.framework"), @"resources") ||
        !has_version(read_bundle(root, @"Platform.bundle"), @"macos"))
    {
        return 5;
    }
    NSString* const empty_bundles[] = {
        @"Empty.bundle",     @"Array.bundle", @"Malformed.bundle", @"Truncated.bundle",
        @"Oversized.bundle", @"Pipe.bundle",  @"NonApple.bundle",
    };
    for (unsigned i = 0; i < sizeof(empty_bundles) / sizeof(empty_bundles[0]); ++i)
    {
        NSDictionary* info = read_bundle(root, empty_bundles[i]);
        if (!info || [info count] != 0)
        {
            return 6;
        }
    }
    NSDictionary* missing = read_bundle(root, @"Missing.bundle");
    NSDictionary* file = read_bundle(root, @"Flat.bundle/Info.plist");
    if (!missing || [missing count] != 0 || !file || [file count] != 0)
    {
        return 8;
    }
    if (CFBundleCopyInfoDictionaryInDirectory(0) ||
        CFBundleCopyInfoDictionaryInDirectory((__bridge const void*)@"not a URL") ||
        CFBundleCopyInfoDictionaryInDirectory(
            (__bridge const void*)[NSURL URLWithString:@"https://example.invalid/"]) ||
        CFBundleCopyInfoDictionaryInDirectory(
            (__bridge const void*)[NSURL URLWithString:@"file://remote.invalid/tmp"]))
    {
        return 7;
    }
    return 0;
}
