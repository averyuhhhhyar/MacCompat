// SPDX-License-Identifier: GPL-3.0-or-later
#import <Foundation/NSArray.h>
#include <logic_compat/gameplaykit/rtree.h>
#include <objc/runtime.h>

typedef float Point2 __attribute__((ext_vector_type(2)));

@interface LCSpatialEntry : NSObject
{
  @public
    id element;
    Point2 minimum;
    Point2 maximum;
}
@end

@implementation LCSpatialEntry
@end

@interface GKRTree : NSObject
+ (instancetype)treeWithMaxNumberOfChildren:(NSUInteger)capacity;
- (instancetype)initWithMaxNumberOfChildren:(NSUInteger)capacity;
- (void)addElement:(id)object
    boundingRectMin:(Point2)low
    boundingRectMax:(Point2)high
      splitStrategy:(NSInteger)strategy;
- (NSArray*)elementsInBoundingRectMin:(Point2)low rectMax:(Point2)high;
- (void)removeElement:(id)object boundingRectMin:(Point2)low boundingRectMax:(Point2)high;
@end

@implementation GKRTree
{
    NSMutableArray<LCSpatialEntry*>* _entries;
}

+ (instancetype)treeWithMaxNumberOfChildren:(NSUInteger)capacity
{
    return [[self alloc] initWithMaxNumberOfChildren:capacity];
}

- (instancetype)init
{
    return [self initWithMaxNumberOfChildren:0];
}

- (instancetype)initWithMaxNumberOfChildren:(NSUInteger)capacity
{
    // A flat index preserves spatial membership; capacity and strategy only affect tree packing.
    self = [super init];
    if (self)
    {
        _entries = [NSMutableArray new];
    }
    return self;
}

- (void)addElement:(id)object
    boundingRectMin:(Point2)low
    boundingRectMax:(Point2)high
      splitStrategy:(NSInteger)strategy
{
    if (!object)
    {
        return;
    }
    LCSpatialEntry* entry = [LCSpatialEntry new];
    entry->element = object;
    entry->minimum = low;
    entry->maximum = high;
    [_entries addObject:entry];
}

- (NSArray*)elementsInBoundingRectMin:(Point2)low rectMax:(Point2)high
{
    NSMutableArray* matches = [NSMutableArray array];
    for (LCSpatialEntry* entry in _entries)
    {
        if (entry->minimum.x <= high.x && low.x <= entry->maximum.x && entry->minimum.y <= high.y &&
            low.y <= entry->maximum.y)
        {
            [matches addObject:entry->element];
        }
    }
    return [matches copy];
}

- (void)removeElement:(id)object boundingRectMin:(Point2)low boundingRectMax:(Point2)high
{
    for (NSUInteger i = 0; i < _entries.count; ++i)
    {
        LCSpatialEntry* entry = _entries[i];
        if (entry->element == object && low.x <= entry->minimum.x && high.x >= entry->maximum.x &&
            low.y <= entry->minimum.y && high.y >= entry->maximum.y)
        {
            [_entries removeObjectAtIndex:i];
            return;
        }
    }
}

@end

void* logic_compat_gameplaykit_rtree_class(void)
{
    return (__bridge void*)objc_lookUpClass("GKRTree");
}
