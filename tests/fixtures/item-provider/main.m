// SPDX-License-Identifier: GPL-3.0-or-later
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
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
- (NSString*)domain;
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

@interface NSDate : NSObject
+ (instancetype)dateWithTimeIntervalSinceNow:(double)seconds;
@end
@interface NSConditionLock : NSObject
- (void)lock;
- (signed char)lockBeforeDate:(NSDate*)limit;
- (signed char)lockWhenCondition:(long)value beforeDate:(NSDate*)limit;
- (void)unlock;
- (void)unlockWithCondition:(long)value;
@end
@interface NSThread : NSObject
+ (void)detachNewThreadWithBlock:(void (^)(void))block;
@end

static int waitForSuccess(NSConditionLock* gate, NSDate* deadline)
{
    if (![gate lockWhenCondition:1 beforeDate:deadline])
        return 0;
    [gate unlock];
    return 1;
}

@interface LoaderCapture : NSObject
@property(nonatomic, copy) void (^onRelease)(void);
- (unsigned char)byte;
@end

@implementation LoaderCapture
- (unsigned char)byte
{
    return 9;
}
- (void)dealloc
{
    _onRelease();
}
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

static int replaceLoader(NSItemProvider* provider)
{
    NSConditionLock* teardown = [NSConditionLock new];
    @autoreleasepool
    {
        LoaderCapture* capture = [LoaderCapture new];
        capture.onRelease = ^{
          NSConditionLock* gate = [NSConditionLock new];
          NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:3];
          [NSThread detachNewThreadWithBlock:^{
            @autoreleasepool
            {
                NSArray* types = [provider registeredTypeIdentifiers];
                [gate lock];
                [gate unlockWithCondition:types.count == 2];
            }
          }];
          int queried = waitForSuccess(gate, deadline);
          [teardown lock];
          [teardown unlockWithCondition:queried];
        };
        [provider
            registerDataRepresentationForTypeIdentifier:@"public.plain-text"
                                             visibility:0
                                            loadHandler:^NSProgress*(Completion complete) {
                                              unsigned char byte = [capture byte];
                                              complete([NSData dataWithBytes:&byte length:1], 0);
                                              return 0;
                                            }];
    }
    @autoreleasepool
    {
        add(provider, @"public.data", 19);
        add(provider, @"public.plain-text", 73);
    }
    return waitForSuccess(teardown, [NSDate dateWithTimeIntervalSinceNow:3]);
}

static int checkLoad(NSItemProvider* provider, int (^accept)(NSData*, NSError*))
{
    NSConditionLock* gate = [NSConditionLock new];
    NSDate* deadline = [NSDate dateWithTimeIntervalSinceNow:3];
    [gate lock];
    NSProgress* progress;
    @autoreleasepool
    {
        progress =
            [provider loadDataRepresentationForTypeIdentifier:@"public.plain-text"
                                            completionHandler:^(NSData* data, NSError* error) {
                                              if ([gate lockBeforeDate:deadline])
                                                  [gate unlockWithCondition:accept(data, error)];
                                            }];
    }
    [gate unlock];
    return waitForSuccess(gate, deadline) && progress.completedUnitCount == 1;
}

int main(void)
{
    @autoreleasepool
    {
        NSItemProvider* provider = [NSItemProvider new];
        NSArray* empty = [provider registeredTypeIdentifiers];
        if (!empty || empty.count)
            return 1;
        if (!replaceLoader(provider))
            return 5;
        NSArray* types = [provider registeredTypeIdentifiers];
        if (empty.count || types.count != 2 ||
            ![[types objectAtIndex:0] isEqualToString:@"public.plain-text"] ||
            ![[types objectAtIndex:1] isEqualToString:@"public.data"])
            return 2;
        if (!checkLoad(provider, ^int(NSData* bytes, NSError* error) {
              return bytes.length == 1 && !error && *(const unsigned char*)bytes.bytes == 73;
            }))
            return 3;
        NSItemProvider* other = [NSItemProvider new];
        if (!checkLoad(other, ^int(NSData* bytes, NSError* error) {
              return !bytes && error.code == -1000 &&
                     [error.domain isEqualToString:@"NSItemProviderErrorDomain"];
            }))
            return 4;
        return 73;
    }
}
