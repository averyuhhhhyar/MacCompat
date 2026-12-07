// SPDX-License-Identifier: GPL-3.0-or-later
#import "guest.h"

typedef struct GuestStream GuestStream;
extern GuestStream* __stderrp;
extern int guest_fprintf(GuestStream* stream, const char* format, ...) __asm__("_fprintf")
    __attribute__((format(printf, 2, 3)));

@interface ModelNode : NSObject
@end

@implementation ModelNode
- (signed char)isEqual:(id)other
{
    return [other isKindOfClass:[ModelNode class]];
}
- (unsigned long)hash
{
    return 1;
}
@end

typedef struct
{
    int left, bottom, right, top;
} Box;

enum
{
    NodeCount = 4,
    LocationCount = 36,
    Steps = 256
};

static Box location(unsigned index)
{
    int x = (int)(index % 6);
    int y = (int)(index / 6);
    return (Box){x, y, x + 2, y + 2};
}

// Use different scales and origins so a swapped coordinate or corner is observable.
static Point2 point(int x, int y)
{
    return (Point2){x * 1.75f - 8.125f, y * 3.25f + 90.5f};
}

static void insert(GKRTree* tree, id node, Box box)
{
    [tree addElement:node
        boundingRectMin:point(box.left, box.bottom)
        boundingRectMax:point(box.right, box.top)
          splitStrategy:3];
}

static void erase(GKRTree* tree, id node, Box box)
{
    [tree removeElement:node
        boundingRectMin:point(box.left, box.bottom)
        boundingRectMax:point(box.right, box.top)];
}

static NSArray* query(GKRTree* tree, Box box)
{
    return [tree elementsInBoundingRectMin:point(box.left, box.bottom)
                                   rectMax:point(box.right, box.top)];
}

static unsigned random_word(unsigned* state)
{
    unsigned x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

// With integer lattice endpoints, two closed rectangles intersect exactly when they
// share a lattice point. Edge inclusion and duplicate multiplicity are adapter policies.
static unsigned long long footprint(Box box)
{
    unsigned long long bits = 0;
    for (int y = box.bottom; y <= box.top; ++y)
    {
        for (int x = box.left; x <= box.right; ++x)
        {
            bits |= 1ULL << (8 * y + x);
        }
    }
    return bits;
}

typedef struct
{
    unsigned count[NodeCount][LocationCount];
    unsigned long long footprints[LocationCount];
} Model;

static int matches(const Model* model, id const nodes[], NSArray* hits, Box region)
{
    if (!hits)
    {
        return 0;
    }
    unsigned long actual[NodeCount] = {0};
    for (unsigned long i = 0; i < hits.count; ++i)
    {
        id hit = [hits objectAtIndex:i];
        unsigned n = 0;
        while (n < NodeCount && nodes[n] != hit)
        {
            ++n;
        }
        if (n == NodeCount)
        {
            return 0;
        }
        ++actual[n];
    }
    unsigned long long mask = footprint(region);
    for (unsigned n = 0; n < NodeCount; ++n)
    {
        unsigned expected = 0;
        for (unsigned k = 0; k < LocationCount; ++k)
        {
            if (mask & model->footprints[k])
            {
                expected += model->count[n][k];
            }
        }
        if (actual[n] != expected)
        {
            return 0;
        }
    }
    return 1;
}

static int check_seed(unsigned seed)
{
    GKRTree* tree = [[GKRTree alloc] initWithMaxNumberOfChildren:50000];
    Model model = {0};
    id nodes[NodeCount];
    for (unsigned n = 0; n < NodeCount; ++n)
    {
        nodes[n] = [ModelNode new];
    }
    for (unsigned k = 0; k < LocationCount; ++k)
    {
        model.footprints[k] = footprint(location(k));
    }
    unsigned state = seed;
    Box all = {0, 0, 7, 7};
    for (unsigned step = 0; step < Steps; ++step)
    {
        @autoreleasepool
        {
            unsigned n = random_word(&state) % NodeCount;
            unsigned k = random_word(&state) % LocationCount;
            switch (random_word(&state) % 5)
            {
            case 0:
            case 1:
                insert(tree, nodes[n], location(k));
                ++model.count[n][k];
                break;
            case 2:
            case 3:
                erase(tree, nodes[n], location(k));
                if (model.count[n][k])
                {
                    --model.count[n][k];
                }
                break;
            }
            int x = (int)(random_word(&state) % 8);
            int y = (int)(random_word(&state) % 8);
            int right = x + (int)(random_word(&state) % (8 - x));
            int top = y + (int)(random_word(&state) % (8 - y));
            Box region = {x, y, right, top};
            if (!matches(&model, nodes, query(tree, region), region) ||
                !matches(&model, nodes, query(tree, all), all))
            {
                guest_fprintf(__stderrp, "spatial model mismatch: seed=%x step=%u\n", seed, step);
                return 0;
            }
        }
    }
    return 1;
}

static int check_frame_change(void)
{
    Box old = {-5, -4, 9, 12}, moved = {1, 2, 5, 7}, oldOnly = {-4, -3, -2, -1};
    __weak id observed;
    __weak id peerObserved;
    NSArray* snapshot;
    @autoreleasepool
    {
        GKRTree* tree = [[GKRTree alloc] initWithMaxNumberOfChildren:50000];
        id node = [ModelNode new];
        id peer = [ModelNode new];
        if (!node || !peer || node == peer || ![node isEqual:peer])
        {
            return 21;
        }
        observed = node;
        peerObserved = peer;
        insert(tree, peer, old);
        insert(tree, node, old);
        // A frame change can add a smaller new frame before removing the containing old one.
        insert(tree, node, moved);
        erase(tree, node, old);
        NSArray* left = query(tree, oldOnly);
        if (left.count != 1 || [left objectAtIndex:0] != peer)
        {
            return 22;
        }
        erase(tree, peer, old);
        insert(tree, node, moved);
        snapshot = query(tree, moved);
        erase(tree, node, moved);
        NSArray* single = query(tree, moved);
        if (single.count != 1 || [single objectAtIndex:0] != node)
        {
            return 23;
        }
        erase(tree, node, moved);
        NSArray* empty = query(tree, old);
        if (!empty || empty.count != 0)
        {
            return 24;
        }
    }
    @autoreleasepool
    {
        if (peerObserved || !observed || snapshot.count != 2 ||
            [snapshot objectAtIndex:0] != observed || [snapshot objectAtIndex:1] != observed)
        {
            return 25;
        }
        snapshot = (id)0;
    }
    return observed ? 26 : 74;
}

int check_spatial_model(void)
{
    const unsigned seeds[] = {0x1u, 0x5895u, 0xa17c39efu, 0xdeadbeefu};
    for (unsigned i = 0; i < sizeof(seeds) / sizeof(seeds[0]); ++i)
    {
        if (!check_seed(seeds[i]))
        {
            return 20;
        }
    }
    return check_frame_change();
}
