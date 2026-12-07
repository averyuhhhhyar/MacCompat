// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

typedef float Point2 __attribute__((ext_vector_type(2)));

__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)alloc;
+ (instancetype)new;
+ (Class)class;
- (signed char)isKindOfClass:(Class)type;
- (signed char)isEqual:(id)other;
@end

@interface NSArray : NSObject
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
@end

@interface GKRTree : NSObject
+ (instancetype)treeWithMaxNumberOfChildren:(unsigned long)capacity;
- (instancetype)initWithMaxNumberOfChildren:(unsigned long)capacity;
- (void)addElement:(id)object
    boundingRectMin:(Point2)low
    boundingRectMax:(Point2)high
      splitStrategy:(long)strategy;
- (NSArray*)elementsInBoundingRectMin:(Point2)low rectMax:(Point2)high;
- (void)removeElement:(id)object boundingRectMin:(Point2)low boundingRectMax:(Point2)high;
@end
