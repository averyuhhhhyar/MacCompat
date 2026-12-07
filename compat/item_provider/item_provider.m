// SPDX-License-Identifier: GPL-3.0-or-later
#include <Block.h>
#import <Foundation/NSArray.h>
#import <Foundation/NSError.h>
#import <Foundation/NSException.h>
#import <Foundation/NSObject.h>
#import <Foundation/NSOperation.h>
#import <Foundation/NSProgress.h>
#import <Foundation/NSString.h>
#include <logic_compat/item_provider/data.h>
#include <objc/runtime.h>

@class NSData;
typedef void (^DataCompletion)(NSData*, NSError*);
typedef NSProgress* (^DataLoader)(DataCompletion);

@interface LCItemDataEntry : NSObject
@property(nonatomic, readonly) NSString* identifier;
- (instancetype)initWithType:(NSString*)identifier loader:(__unsafe_unretained DataLoader)loader;
- (NSProgress*)load:(__unsafe_unretained DataCompletion)completion;
@end

@implementation LCItemDataEntry
{
    void* _loader;
}
- (instancetype)initWithType:(NSString*)identifier loader:(__unsafe_unretained DataLoader)loader
{
    self = [super init];
    if (self)
    {
        _identifier = [identifier copy];
        _loader = _Block_copy((__bridge const void*)loader);
    }
    return self;
}
- (void)dealloc
{
    _Block_release(_loader);
}
- (NSProgress*)load:(__unsafe_unretained DataCompletion)completion
{
    __unsafe_unretained DataLoader load = (__bridge DataLoader)_loader;
    // Intel ARC callers may discard objc_retain's result. Give them a stable heap block,
    // since libobjc2's retain of a stack block can return a different address.
    void* copy = _Block_copy((__bridge const void*)completion);
    @try
    {
        return load((__bridge DataCompletion)copy);
    }
    @finally
    {
        _Block_release(copy);
    }
}
@end

@interface LCItemDataCompletion : NSObject
- (instancetype)initWithCallback:(__unsafe_unretained DataCompletion)callback;
- (void)finish:(NSData*)data error:(NSError*)error;
@property(nonatomic, readonly) NSProgress* progress;
@end

@implementation LCItemDataCompletion
{
    void* _callback;
}
static NSOperationQueue* completionQueue;
+ (void)initialize
{
    if (self == [LCItemDataCompletion class])
    {
        completionQueue = [NSOperationQueue new];
    }
}
- (instancetype)initWithCallback:(__unsafe_unretained DataCompletion)callback
{
    self = [super init];
    if (self)
    {
        _callback = _Block_copy((__bridge const void*)callback);
        _progress = [NSProgress discreteProgressWithTotalUnitCount:1];
        _progress.cancellable = NO;
    }
    return self;
}
- (void)dealloc
{
    _Block_release(_callback);
}
- (void)finish:(NSData*)data error:(NSError*)error
{
    NSBlockOperation* delivery = [NSBlockOperation new];
    [delivery addExecutionBlock:^{
      self->_progress.completedUnitCount = 1;
      __unsafe_unretained DataCompletion callback = (__bridge DataCompletion)self->_callback;
      callback(data, error);
    }];
    [completionQueue addOperation:delivery];
}
@end

static char registryKey;

// These methods run on the actual NSItemProvider receiver, which owns the registry.
@interface LCItemProviderDataMethods : NSObject
@end

@implementation LCItemProviderDataMethods
- (instancetype)init
{
    return [super init];
}

- (void)registerDataRepresentationForTypeIdentifier:(NSString*)identifier
                                         visibility:(NSInteger)visibility
                                        loadHandler:(__unsafe_unretained DataLoader)loader
{
    if (!identifier.length || !loader || visibility != 0)
    {
        [NSException
             raise:NSInvalidArgumentException
            format:
                @"Expected a public data representation with a type identifier and load handler"];
    }
    LCItemDataEntry* entry = [[LCItemDataEntry alloc] initWithType:identifier loader:loader];
    // The old loader's captured objects may re-enter the provider during deallocation.
    __attribute__((objc_precise_lifetime)) LCItemDataEntry* displaced = nil;
    @synchronized(self)
    {
        NSMutableArray<LCItemDataEntry*>* entries = objc_getAssociatedObject(self, &registryKey);
        if (!entries)
        {
            entries = [NSMutableArray new];
            objc_setAssociatedObject(self, &registryKey, entries,
                                     OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        }
        for (NSUInteger i = 0; i < entries.count; ++i)
        {
            if ([entries[i].identifier isEqualToString:identifier])
            {
                displaced = entries[i];
                entries[i] = entry;
                break;
            }
        }
        if (!displaced)
        {
            [entries addObject:entry];
        }
    }
}

- (NSArray<NSString*>*)registeredTypeIdentifiers
{
    @synchronized(self)
    {
        NSArray* entries = objc_getAssociatedObject(self, &registryKey);
        NSMutableArray* types = [NSMutableArray arrayWithCapacity:entries.count];
        for (LCItemDataEntry* entry in entries)
        {
            [types addObject:entry.identifier];
        }
        return [types copy];
    }
}

- (NSProgress*)loadDataRepresentationForTypeIdentifier:(NSString*)identifier
                                     completionHandler:
                                         (__unsafe_unretained DataCompletion)completion
{
    LCItemDataEntry* match = nil;
    @synchronized(self)
    {
        for (LCItemDataEntry* entry in objc_getAssociatedObject(self, &registryKey))
        {
            if ([entry.identifier isEqualToString:identifier])
            {
                match = entry;
                break;
            }
        }
    }
    LCItemDataCompletion* result = [[LCItemDataCompletion alloc] initWithCallback:completion];
    if (!match)
    {
        [result finish:nil
                 error:[NSError errorWithDomain:@"NSItemProviderErrorDomain"
                                           code:-1000
                                       userInfo:nil]];
        return result.progress;
    }
    NSProgress* child = [match load:^(NSData* data, NSError* error) {
      [result finish:data error:error];
    }];
    return child ? child : result.progress;
}
@end

void logic_compat_install_item_provider_data(void)
{
    Class provider = objc_lookUpClass("NSItemProvider");
    Class methods = [LCItemProviderDataMethods class];
    const SEL selectors[] = {
        @selector(init),
        @selector(registeredTypeIdentifiers),
        @selector(registerDataRepresentationForTypeIdentifier:visibility:loadHandler:),
        @selector(loadDataRepresentationForTypeIdentifier:completionHandler:)
    };
    for (unsigned i = 0; i < sizeof(selectors) / sizeof(selectors[0]); ++i)
    {
        Method method = class_getInstanceMethod(methods, selectors[i]);
        class_replaceMethod(provider, selectors[i], method_getImplementation(method),
                            method_getTypeEncoding(method));
    }
}
