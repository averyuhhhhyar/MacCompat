// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
+ (Class)class;
- (signed char)isKindOfClass:(Class)classObject;
@end

@interface NSArray : NSObject
+ (instancetype)arrayWithObjects:(const id[])objects count:(unsigned long)count;
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
@end

@interface NSMutableArray : NSArray
- (void)addObject:(id)object;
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

static int initialized;

__attribute__((constructor)) static void check_empty_collections(void)
{
    initialized = [__NSArray0__ isKindOfClass:[NSArray class]] && [__NSArray0__ count] == 0 &&
                  [__NSDictionary0__ isKindOfClass:[NSDictionary class]] &&
                  [__NSDictionary0__ count] == 0;
}

int main(void)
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
    }
    return 0;
}
