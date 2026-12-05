// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free ARC program for the Darwin-layout runtime. main returns 0, or the
// line of the first failed check.

typedef signed char BOOL;
#define nil ((id)0)
@class Protocol;

// The isa is declared because clang fixes the ivar offsets of NSObject
// subclasses at compile time from this layout.
__attribute__((objc_root_class))
@interface NSObject
{
    Class isa;
}
+ (instancetype)alloc;
+ (instancetype)new;
+ (Class)class;
+ (BOOL)conformsToProtocol:(Protocol*)protocol;
+ (BOOL)instancesRespondToSelector:(SEL)selector;
- (instancetype)init;
- (void)dealloc;
- (Class)class;
- (Class)superclass;
- (BOOL)isKindOfClass:(Class)cls;
- (BOOL)isMemberOfClass:(Class)cls;
- (BOOL)respondsToSelector:(SEL)selector;
- (BOOL)conformsToProtocol:(Protocol*)protocol;
- (id)performSelector:(SEL)selector;
@end

struct Quad
{
    long a, b, c, d;
};

@protocol Scoring
- (long)score;
@optional
- (long)bonus;
@end

@protocol Ranked <Scoring>
- (long)rank;
@end

@protocol Unrelated
- (void)unrelated;
@end

static long load_order;
static long base_loaded;
static long category_loaded;
static long base_initialized;
static long derived_initialized_as_base;
static long deallocated;
static long last_deallocated_seed;

@interface Base : NSObject <Ranked>
{
    long _seed;
}
@property(nonatomic) long value;
@property(atomic, strong) id partner;
@property(nonatomic, strong) Base* next;
+ (long)answer;
- (instancetype)initWithSeed:(long)seed;
- (long)score;
- (long)rank;
- (struct Quad)quadPlus:(long)offset;
- (double)scale:(double)factor by:(long)count plus:(double)term;
- (long double)extended;
- (long)sum:(long)a b:(long)b c:(long)c d:(long)d e:(long)e f:(long)f g:(long)g;
- (id)itself;
@end

@interface Base (Doubling)
- (long)doubled;
+ (long)categoryAnswer;
@end

@interface Derived : Base
{
    char _flag;
    double _weight;
}
- (double)weight;
@end

__attribute__((objc_root_class))
@interface LocalRoot
+ (long)token;
@end

@implementation Base
+ (void)load
{
    base_loaded = ++load_order;
}

+ (void)initialize
{
    if (self == [Base class])
    {
        ++base_initialized;
    }
    else
    {
        ++derived_initialized_as_base;
    }
}

+ (long)answer
{
    return 42;
}

- (instancetype)initWithSeed:(long)seed
{
    self = [super init];
    if (self)
    {
        _seed = seed;
    }
    return self;
}

- (void)dealloc
{
    ++deallocated;
    last_deallocated_seed = _seed;
}

- (long)score
{
    return _seed + self.value;
}

- (long)rank
{
    return 1;
}

- (struct Quad)quadPlus:(long)offset
{
    return (struct Quad){_seed, _seed + offset, _seed + 2 * offset, _seed + 3 * offset};
}

- (double)scale:(double)factor by:(long)count plus:(double)term
{
    return factor * (double)count + term;
}

- (long double)extended
{
    return (long double)_seed + 0.5L;
}

- (long)sum:(long)a b:(long)b c:(long)c d:(long)d e:(long)e f:(long)f g:(long)g
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g;
}

- (id)itself
{
    return self;
}
@end

@implementation Base (Doubling)
+ (void)load
{
    category_loaded = ++load_order;
}

- (long)doubled
{
    return 2 * [self score];
}

+ (long)categoryAnswer
{
    return [self answer] + 1;
}
@end

@implementation Derived
- (instancetype)initWithSeed:(long)seed
{
    self = [super initWithSeed:seed];
    if (self)
    {
        _flag = 7;
        _weight = 2.5;
    }
    return self;
}

- (long)score
{
    return [super score] + 1000;
}

- (long)bonus
{
    return _flag;
}

- (double)weight
{
    return _weight;
}
@end

@implementation LocalRoot
+ (long)token
{
    return 77;
}
@end

#define CHECK(condition)                                                                           \
    do                                                                                             \
    {                                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            return __LINE__;                                                                       \
        }                                                                                          \
    } while (0)

static int lifetime(void)
{
    long before = deallocated;
    @autoreleasepool
    {
        Base* first = [[Base alloc] initWithSeed:11];
        Base* second = [[Derived alloc] initWithSeed:12];
        first.next = second;
        first.partner = second;
        CHECK(first.partner == second);
        CHECK([first itself] == first);
        second = nil;
        CHECK(deallocated == before);
        first.partner = nil;
        CHECK(deallocated == before);
        first = nil;
    }
    CHECK(deallocated == before + 2);
    // The Derived instance is released by the destructor of the Base ivar.
    CHECK(last_deallocated_seed == 12);
    return 0;
}

#ifdef MACCOMPAT_FOUNDATION
typedef struct
{
    unsigned long location;
    unsigned long length;
} NSRange;

@interface NSArray : NSObject
- (unsigned long)count;
- (id)objectAtIndex:(unsigned long)index;
- (NSArray*)subarrayWithRange:(NSRange)range;
@end

@interface NSMutableArray : NSArray
- (void)addObject:(id)object;
@end

@interface NSString : NSObject
+ (NSString*)pathWithComponents:(NSArray*)components;
- (NSArray*)pathComponents;
- (const char*)UTF8String;
- (unsigned long)length;
@end

@interface NSBundle : NSObject
+ (NSBundle*)mainBundle;
- (NSString*)bundlePath;
@end

static BOOL same(const char* left, const char* right)
{
    while (*left && *left == *right)
    {
        ++left;
        ++right;
    }
    return *left == *right;
}

// The independent launcher's path computation, then a guest object owned by
// a Foundation collection.
static int foundation(void)
{
    long before = deallocated;
    @autoreleasepool
    {
        NSString* path = [[NSBundle mainBundle] bundlePath];
        CHECK(path != nil);
        NSArray* components = [path pathComponents];
        unsigned long count = [components count];
        CHECK(count >= 3);
        NSString* last = [components objectAtIndex:count - 1];
        CHECK(same([last UTF8String], "chained") || same([last UTF8String], "legacy"));
        CHECK(same([[components objectAtIndex:0] UTF8String], "/"));
        NSString* parent =
            [NSString pathWithComponents:[components subarrayWithRange:(NSRange){0, count - 1}]];
        CHECK([parent length] + 1 + [last length] == [path length]);
        NSArray* again = [parent pathComponents];
        CHECK([again count] == count - 1);

        NSMutableArray* owners = [NSMutableArray new];
        Base* object = [[Derived alloc] initWithSeed:21];
        [owners addObject:object];
        [owners addObject:object];
        object = nil;
        CHECK(deallocated == before);
        CHECK([[owners objectAtIndex:1] score] == 1021);
        owners = nil;
        CHECK(deallocated == before + 1 && last_deallocated_seed == 21);
    }
    return 0;
}
#endif

int main(void)
{
    CHECK(base_loaded == 1 && category_loaded == 2);
    CHECK(base_initialized == 0);
    CHECK([Base answer] == 42);
    CHECK(base_initialized == 1 && derived_initialized_as_base == 0);
    CHECK([Derived answer] == 42);
    CHECK(base_initialized == 1 && derived_initialized_as_base == 1);
    CHECK([Derived categoryAnswer] == 43);
    CHECK([LocalRoot token] == 77);

    Derived* object = [[Derived alloc] initWithSeed:5];
    CHECK(object != nil);
    object.value = 30;
    CHECK(object.value == 30);
    CHECK([object score] == 1035);
    CHECK([object doubled] == 2070);
    CHECK([object bonus] == 7);
    CHECK([object weight] == 2.5);
    CHECK([object rank] == 1);
    struct Quad quad = [object quadPlus:3];
    CHECK(quad.a == 5 && quad.b == 8 && quad.c == 11 && quad.d == 14);
    CHECK([object scale:1.5 by:4 plus:0.25] == 6.25);
    CHECK([object extended] == 5.5L);
    CHECK([object sum:1 b:2 c:3 d:4 e:5 f:6 g:7] == 140);

    CHECK([object class] == [Derived class]);
    CHECK([object superclass] == [Base class]);
    CHECK([object isKindOfClass:[Base class]]);
    CHECK([object isKindOfClass:[NSObject class]]);
    CHECK(![object isMemberOfClass:[Base class]]);
    CHECK([object respondsToSelector:@selector(doubled)]);
    CHECK([object respondsToSelector:@selector(bonus)]);
    CHECK(![object respondsToSelector:@selector(unrelated)]);
    CHECK(![Base instancesRespondToSelector:@selector(bonus)]);
    CHECK([object conformsToProtocol:@protocol(Scoring)]);
    CHECK([Derived conformsToProtocol:@protocol(Ranked)]);
    CHECK(![object conformsToProtocol:@protocol(Unrelated)]);
    CHECK([object performSelector:@selector(itself)] == object);

    Base* missing = nil;
    CHECK([missing score] == 0);
    CHECK([missing scale:2 by:2 plus:2] == 0);
    CHECK([missing itself] == nil);

    Base* fresh = [Base new];
    CHECK([fresh score] == 0);
    int status = lifetime();
#ifdef MACCOMPAT_FOUNDATION
    if (status == 0)
    {
        status = foundation();
    }
#endif
    return status;
}
