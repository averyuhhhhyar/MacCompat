// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)new;
@end

#define nil ((id)0)

@interface NSString : NSObject
+ (instancetype)stringWithUTF8String:(const char*)bytes;
- (signed char)isEqualToString:(NSString*)other;
@end

@interface NSNumber : NSObject
+ (instancetype)numberWithBool:(signed char)value;
@end

@interface NSArray : NSObject
+ (instancetype)arrayWithObjects:(const id[])objects count:(unsigned long)count;
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
@end

@interface NSMutableArray : NSArray
- (void)addObject:(id)object;
@end

@interface NSFileManager : NSObject
+ (instancetype)defaultManager;
- (signed char)removeItemAtPath:(NSString*)path error:(id*)error;
@end

@interface NSThread : NSObject
+ (void)sleepForTimeInterval:(double)seconds;
@end

extern int strcmp(const char*, const char*);
extern long write(int fd, const void* bytes, unsigned long length);
extern NSString* const kCFPreferencesCurrentUser;
extern NSString* const kCFPreferencesAnyHost;
extern const void* CFPreferencesCopyAppValue(const void* key, const void* domain);
extern void CFPreferencesSetValue(const void* key, const void* value, const void* domain,
                                  const void* user, const void* host);
extern unsigned char CFPreferencesSynchronize(const void* domain, const void* user,
                                              const void* host);
extern unsigned char CFBooleanGetValue(const void* value);

static NSString* const first = @"org.maccompat.preferences.first";
static NSString* const second = @"org.maccompat.preferences.second";

static id copy_value(NSString* key, NSString* domain)
{
    return (__bridge_transfer id)CFPreferencesCopyAppValue((__bridge const void*)key,
                                                           (__bridge const void*)domain);
}

static void set_value(NSString* key, id value, NSString* domain)
{
    CFPreferencesSetValue((__bridge const void*)key, (__bridge const void*)value,
                          (__bridge const void*)domain,
                          (__bridge const void*)kCFPreferencesCurrentUser,
                          (__bridge const void*)kCFPreferencesAnyHost);
}

static unsigned char synchronize(NSString* domain)
{
    return CFPreferencesSynchronize((__bridge const void*)domain,
                                    (__bridge const void*)kCFPreferencesCurrentUser,
                                    (__bridge const void*)kCFPreferencesAnyHost);
}

static int seed(void)
{
    if (copy_value(@"shared", first) || copy_value(@"shared", second) ||
        ![kCFPreferencesCurrentUser isEqualToString:@"kCFPreferencesCurrentUser"] ||
        ![kCFPreferencesAnyHost isEqualToString:@"kCFPreferencesAnyHost"])
    {
        return 1;
    }

    NSMutableArray* array = [NSMutableArray new];
    [array addObject:@"first"];
    set_value(@"shared", array, first);
    [array addObject:@"mutated after set"];
    set_value(@"flag", [NSNumber numberWithBool:1], first);
    set_value(@"shared", @"second", second);
    set_value(@"shared", [NSObject new], second);
    set_value(@"shared", @"escaped", @"../outside");
    CFPreferencesSetValue((__bridge const void*)@"shared", (__bridge const void*)@"wrong user",
                          (__bridge const void*)second, (__bridge const void*)@"another user",
                          (__bridge const void*)kCFPreferencesAnyHost);
    if (synchronize(@"../outside") || copy_value(@"shared", @"../outside") ||
        CFPreferencesSynchronize((__bridge const void*)second,
                                 (__bridge const void*)kCFPreferencesCurrentUser,
                                 (__bridge const void*)@"specific host"))
    {
        return 2;
    }

    NSArray* snapshot = copy_value(@"shared", first);
    return [snapshot count] == 1 && [[snapshot objectAtIndex:0] isEqualToString:@"first"] &&
                   [copy_value(@"shared", second) isEqualToString:@"second"] &&
                   synchronize(first) && synchronize(second)
               ? 0
               : 3;
}

static int remove_value(void)
{
    NSArray* array = copy_value(@"shared", first);
    id flag = copy_value(@"flag", first);
    if ([array count] != 1 || ![[array objectAtIndex:0] isEqualToString:@"first"] || !flag ||
        !CFBooleanGetValue((__bridge const void*)flag) ||
        ![copy_value(@"shared", second) isEqualToString:@"second"])
    {
        return 4;
    }
    set_value(@"shared", nil, first);
    return !copy_value(@"shared", first) && synchronize(first) && [array count] == 1 ? 0 : 5;
}

static int verify_deleted(void)
{
    id flag = copy_value(@"flag", first);
    return !copy_value(@"shared", first) && flag && CFBooleanGetValue((__bridge const void*)flag) &&
                   [copy_value(@"shared", second) isEqualToString:@"second"]
               ? 0
               : 6;
}

static int retry(NSString* obstruction)
{
    if (copy_value(@"shared", first))
    {
        return 7;
    }
    set_value(@"shared", @"retried", first);
    if (synchronize(first) || ![copy_value(@"shared", first) isEqualToString:@"retried"])
    {
        return 8;
    }
    if (obstruction)
    {
        if (![[NSFileManager defaultManager] removeItemAtPath:obstruction error:0] ||
            !synchronize(first))
        {
            return 9;
        }
    }
    return 0;
}

static int synchronize_after_peer(void)
{
    set_value(@"staged", @"first writer", first);
    if (write(1, "ready\n", 6) != 6)
    {
        return 13;
    }
    for (unsigned attempt = 0; attempt < 500; ++attempt)
    {
        if ([copy_value(@"peer", first) isEqualToString:@"second writer"])
        {
            return synchronize(first) ? 0 : 14;
        }
        [NSThread sleepForTimeInterval:0.02];
    }
    return 15;
}

int main(int argc, const char* argv[])
{
    if (argc < 2)
    {
        return 10;
    }
    if (!strcmp(argv[1], "seed"))
    {
        return seed();
    }
    if (!strcmp(argv[1], "delete"))
    {
        return remove_value();
    }
    if (!strcmp(argv[1], "verify"))
    {
        return verify_deleted();
    }
    if (!strcmp(argv[1], "retry"))
    {
        return retry(argc == 3 ? [NSString stringWithUTF8String:argv[2]] : nil);
    }
    if (!strcmp(argv[1], "verify-retry"))
    {
        return [copy_value(@"shared", first) isEqualToString:@"retried"] ? 0 : 11;
    }
    if (!strcmp(argv[1], "stage"))
    {
        return synchronize_after_peer();
    }
    if (!strcmp(argv[1], "peer"))
    {
        set_value(@"peer", @"second writer", first);
        return synchronize(first) ? 0 : 16;
    }
    if (!strcmp(argv[1], "verify-merge"))
    {
        return [copy_value(@"staged", first) isEqualToString:@"first writer"] &&
                       [copy_value(@"peer", first) isEqualToString:@"second writer"]
                   ? 0
                   : 17;
    }
    return 12;
}
