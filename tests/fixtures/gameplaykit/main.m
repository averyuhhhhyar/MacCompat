// SPDX-License-Identifier: GPL-3.0-or-later
typedef float Point2 __attribute__((ext_vector_type(2)));

__attribute__((objc_root_class))
@interface NSObject
+ (instancetype)alloc;
+ (instancetype)new;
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

static unsigned long initializedCapacity;

@interface ConstructionProbe : GKRTree
@end

@implementation ConstructionProbe
- (instancetype)initWithMaxNumberOfChildren:(unsigned long)capacity
{
    initializedCapacity = capacity;
    return [super initWithMaxNumberOfChildren:capacity];
}
@end

static int check_tree(void)
{
    GKRTree* tree = [[GKRTree alloc] initWithMaxNumberOfChildren:50000];
    Point2 low = {-3.5f, 11.25f};
    Point2 high = {2.5f, 17.75f};
    Point2 queryLow = {1.5f, 15.0f};
    Point2 queryHigh = {7.0f, 24.5f};
    NSArray* empty = [tree elementsInBoundingRectMin:low rectMax:high];
    if (!tree || !empty || empty.count != 0)
    {
        return 1;
    }
    __weak id inserted;
    id outside = [NSObject new];
    @autoreleasepool
    {
        id object = [NSObject new];
        inserted = object;
        [tree addElement:object boundingRectMin:low boundingRectMax:high splitStrategy:3];
        [tree addElement:outside
            boundingRectMin:(Point2){3, 4}
            boundingRectMax:(Point2){8, 10}
              splitStrategy:3];
    }
    @autoreleasepool
    {
        NSArray* hits = [tree elementsInBoundingRectMin:queryLow rectMax:queryHigh];
        if (!inserted || hits.count != 1 || [hits objectAtIndex:0] != inserted)
        {
            return 2;
        }
        NSArray* disjointX = [tree elementsInBoundingRectMin:(Point2){10, 12}
                                                     rectMax:(Point2){12, 15}];
        NSArray* disjointY = [tree elementsInBoundingRectMin:(Point2){-2, 20}
                                                     rectMax:(Point2){0, 30}];
        if (!disjointX || disjointX.count != 0 || !disjointY || disjointY.count != 0)
        {
            return 7;
        }
        NSArray* both = [tree elementsInBoundingRectMin:(Point2){-10, -10}
                                                rectMax:(Point2){10, 20}];
        if (both.count != 2 ||
            !(([both objectAtIndex:0] == inserted && [both objectAtIndex:1] == outside) ||
              ([both objectAtIndex:1] == inserted && [both objectAtIndex:0] == outside)))
        {
            return 6;
        }
        [tree removeElement:outside boundingRectMin:low boundingRectMax:high];
        [tree removeElement:inserted boundingRectMin:queryLow boundingRectMax:queryHigh];
        if ([tree elementsInBoundingRectMin:low rectMax:high].count != 1)
        {
            return 3;
        }
        [tree removeElement:inserted
            boundingRectMin:(Point2){-8, 10}
            boundingRectMax:(Point2){4, 18}];
        if ([tree elementsInBoundingRectMin:low rectMax:high].count != 0 ||
            [tree elementsInBoundingRectMin:(Point2){0, 0} rectMax:(Point2){10, 20}].count != 1 ||
            hits.count != 1 || [hits objectAtIndex:0] != inserted)
        {
            return 4;
        }
    }
    return inserted ? 5 : 73;
}

// The SDK requires a nonnull element. Ignoring nil is the adapter's policy.
static int check_nil_rejection(GKRTree* tree)
{
    Point2 low = {1, 2};
    Point2 high = {3, 4};
    id existing = [NSObject new];
    [tree addElement:existing boundingRectMin:low boundingRectMax:high splitStrategy:3];
    [tree addElement:(id)0 boundingRectMin:low boundingRectMax:high splitStrategy:3];
    NSArray* hits = [tree elementsInBoundingRectMin:low rectMax:high];
    if (hits.count != 1 || [hits objectAtIndex:0] != existing)
    {
        return 9;
    }
    [tree removeElement:existing boundingRectMin:low boundingRectMax:high];
    NSArray* empty = [tree elementsInBoundingRectMin:low rectMax:high];
    return empty && empty.count == 0 ? 73 : 10;
}

int main(void)
{
    @autoreleasepool
    {
        int status = check_tree();
        if (status != 73)
        {
            return status;
        }
        __weak GKRTree* factoryTree;
        @autoreleasepool
        {
            GKRTree* tree = [ConstructionProbe treeWithMaxNumberOfChildren:16];
            if (!tree || initializedCapacity != 16)
            {
                return 8;
            }
            factoryTree = tree;
            status = check_nil_rejection(tree);
        }
        return factoryTree ? 11 : status;
    }
}
