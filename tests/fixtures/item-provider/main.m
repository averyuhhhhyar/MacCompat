// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)new;
@end
@interface NSString : NSObject
- (signed char)isEqualToString:(NSString*)other;
@end
@interface NSArray : NSObject
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)i;
@end
@interface NSError : NSObject
- (long)code;
@end
@interface NSProgress : NSObject
- (long long)completedUnitCount;
@end
typedef void (^Completion)(id, NSError*);
@interface NSItemProvider : NSObject
- (NSArray*)registeredTypeIdentifiers;
- (void)registerDataRepresentationForTypeIdentifier:(NSString*)type
                                         visibility:(long)visibility
                                        loadHandler:(NSProgress* (^)(Completion))loader;
- (NSProgress*)loadDataRepresentationForTypeIdentifier:(NSString*)type
                                     completionHandler:(Completion)callback;
@end
@interface NSData : NSObject
+ (instancetype)dataWithBytes:(const void*)bytes length:(unsigned long)length;
- (unsigned long)length;
- (const void*)bytes;
@end

static void add(NSItemProvider* provider, NSString* identifier, unsigned char byte)
{
    [provider registerDataRepresentationForTypeIdentifier:identifier
                                               visibility:0
                                              loadHandler:^NSProgress*(Completion complete) {
                                                complete([NSData dataWithBytes:&byte length:1], 0);
                                                return 0;
                                              }];
}

int main(void)
{
    @autoreleasepool
    {
        NSItemProvider* provider = [NSItemProvider new];
        NSArray* empty = [provider registeredTypeIdentifiers];
        if (!empty || empty.count)
            return 1;
        @autoreleasepool
        {
            add(provider, @"public.plain-text", 9);
            add(provider, @"public.data", 19);
            add(provider, @"public.plain-text", 73);
        }
        NSArray* types = [provider registeredTypeIdentifiers];
        if (empty.count || types.count != 2 ||
            ![[types objectAtIndex:0] isEqualToString:@"public.plain-text"] ||
            ![[types objectAtIndex:1] isEqualToString:@"public.data"])
            return 2;
        __block int result = 3;
        NSProgress* loaded =
            [provider loadDataRepresentationForTypeIdentifier:@"public.plain-text"
                                            completionHandler:^(NSData* bytes, NSError* error) {
                                              if (bytes.length == 1 && !error)
                                                  result = *(const unsigned char*)bytes.bytes;
                                            }];
        if (result != 73 || [loaded completedUnitCount] != 1)
            return 3;
        NSItemProvider* other = [NSItemProvider new];
        __block int missing = 0;
        NSProgress* failed =
            [other loadDataRepresentationForTypeIdentifier:@"public.plain-text"
                                         completionHandler:^(id bytes, NSError* error) {
                                           missing = !bytes && error.code == -1000;
                                         }];
        return missing && [failed completedUnitCount] == 1 ? 73 : 4;
    }
}
