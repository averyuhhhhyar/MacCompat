// SPDX-License-Identifier: GPL-3.0-or-later
// SDK-free ARC program for the Objective-C runtime and Foundation. main
// returns 0, or the line of the first failed check.

#include <stddef.h>

typedef signed char BOOL;
#define nil ((id)0)
@class Protocol;

extern id borrowed_return(void);
extern int check_borrowed_return(void);

void discard_borrowed_return(void)
{
    borrowed_return();
}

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

// Returned in RAX:RDX and in XMM0:XMM1, so through plain objc_msgSend.
struct Pair
{
    long first, second;
};

struct Point
{
    double x, y;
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
- (_Complex long double)spin;
- (struct Pair)pair;
- (struct Point)point;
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

- (struct Pair)pair
{
    return (struct Pair){_seed, -_seed};
}

- (struct Point)point
{
    return (struct Point){(double)_seed, 0.25};
}

- (_Complex long double)spin
{
    return __builtin_complex((long double)_seed, 2.5L);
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

- (struct Quad)quadPlus:(long)offset
{
    struct Quad quad = [super quadPlus:offset];
    quad.d = -quad.d;
    return quad;
}

- (long double)extended
{
    return [super extended] + 100;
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
    CHECK(check_borrowed_return() == 0);
    long before = deallocated;
    @autoreleasepool
    {
        Base* first = [[Base alloc] initWithSeed:11];
        Base* second = [[Derived alloc] initWithSeed:12];
        first.next = second;
        first.partner = second;
        CHECK(first.partner == second);
        CHECK([first itself] == first);
        [second itself];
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

typedef struct objc_ivar* Ivar;
extern Ivar* class_copyIvarList(Class cls, unsigned int* outCount);
extern ptrdiff_t ivar_getOffset(Ivar ivar);
extern Class objc_lookUpClass(const char* name);
extern void free(void* ptr);

static int reflect_ivars(Derived* object)
{
    struct
    {
        unsigned count;
        unsigned sentinel;
    } result = {99, 0xabcddcba};
    CHECK(!class_copyIvarList((Class)0, &result.count) && result.count == 0);
    CHECK(!class_copyIvarList((Class)0, NULL) && ivar_getOffset(NULL) == 0);
    Class empty = objc_lookUpClass("ReturnProbe");
    result.count = 99;
    CHECK(empty && !class_copyIvarList(empty, &result.count) && result.count == 0);

    object.partner = [Base new];
    object.next = [Base new];
    const char* bytes = (__bridge const void*)object;
    Ivar* base = class_copyIvarList([Base class], &result.count);
    CHECK(base && result.count == 4 && !base[4]);
    CHECK(*(const long*)(bytes + ivar_getOffset(base[0])) == 5);
    CHECK(*(const long*)(bytes + ivar_getOffset(base[1])) == 30);
    const void *partner, *next;
    __builtin_memcpy(&partner, bytes + ivar_getOffset(base[2]), sizeof(partner));
    __builtin_memcpy(&next, bytes + ivar_getOffset(base[3]), sizeof(next));
    CHECK(partner == (__bridge const void*)object.partner &&
          next == (__bridge const void*)object.next);
    free(base);

    Ivar* fields = class_copyIvarList([Derived class], &result.count);
    CHECK(fields && result.count == 2 && !fields[2] && result.sentinel == 0xabcddcba);
    Ivar* copy = class_copyIvarList([object class], NULL);
    CHECK(copy && copy != fields && copy[0] == fields[0] && copy[1] == fields[1] && !copy[2]);
    Ivar flag = copy[0], weight = copy[1];
    free(copy);
    free(fields);
    CHECK(*(bytes + ivar_getOffset(flag)) == 7);
    CHECK(*(const double*)(bytes + ivar_getOffset(weight)) == 2.5);
    return 0;
}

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
+ (NSString*)stringWithUTF8String:(const char*)text;
- (NSArray*)pathComponents;
- (const char*)UTF8String;
- (unsigned long)length;
- (unsigned long)hash;
- (unsigned short)characterAtIndex:(unsigned long)index;
- (BOOL)isEqualToString:(NSString*)other;
- (BOOL)hasSuffix:(NSString*)suffix;
- (NSString*)stringByAppendingString:(NSString*)other;
@end

@interface NSMutableDictionary : NSObject
- (void)setObject:(id)object forKey:(id)key;
- (id)objectForKey:(id)key;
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

// String literals are static storage with the Apple layout.
static int literals(void)
{
    @autoreleasepool
    {
        NSString* literal = @"chained";
        NSString* built = [NSString stringWithUTF8String:"chained"];
        CHECK([literal length] == 7 && [literal characterAtIndex:6] == 'd');
        CHECK(same([literal UTF8String], "chained"));
        CHECK([literal isEqualToString:built] && [built isEqualToString:literal]);
        CHECK([literal hash] == [built hash]);
        CHECK([[literal stringByAppendingString:@"!"] length] == 8);
        NSString* accented = @"caf\u00e9";
        CHECK([accented length] == 4 && [accented characterAtIndex:3] == 0xe9);
        CHECK([accented hasSuffix:[NSString stringWithUTF8String:"f\xc3\xa9"]]);

        NSMutableDictionary* table = [NSMutableDictionary new];
        NSString* value = @"value";
        [table setObject:value forKey:literal];
        CHECK([table objectForKey:built] == value);
        CHECK([table objectForKey:@"legacy"] == nil);
    }
    return 0;
}

extern void objc_setAssociatedObject(id object, const void* key, id value, unsigned long policy);
extern id objc_getAssociatedObject(id object, const void* key);

// An associated object is released with its owner; @synchronized balances
// its lock on the normal path.
static int associations_and_locks(void)
{
    static char key;
    long before = deallocated;
    @autoreleasepool
    {
        Base* owner = [[Base alloc] initWithSeed:1];
        Base* attached = [[Base alloc] initWithSeed:2];
        objc_setAssociatedObject(owner, &key, attached, 1); // OBJC_ASSOCIATION_RETAIN_NONATOMIC
        attached = nil;
        CHECK(deallocated == before);
        CHECK([objc_getAssociatedObject(owner, &key) score] == 2);
        long entered = 0;
        @synchronized(owner)
        {
            @synchronized(owner)
            {
                ++entered;
            }
        }
        CHECK(entered == 1);
        owner = nil;
    }
    CHECK(deallocated == before + 2);
    return 0;
}

typedef long (^Adder)(long);

static Adder make_adder(Base* object, long step)
{
    return ^(long value) {
      return value + step + [object score];
    };
}

// Blocks: static, copied to the heap with a captured object, and sharing a
// __block variable. A weak reference is cleared when its object goes away.
static int blocks_and_weak(void)
{
    long before = deallocated;
    @autoreleasepool
    {
        long (^twice)(long) = ^(long value) {
          return 2 * value;
        };
        CHECK(twice(21) == 42);

        Base* captured = [[Base alloc] initWithSeed:100];
        Adder adder = make_adder(captured, 5);
        captured = nil;
        CHECK(deallocated == before);
        CHECK(adder(1) == 106);
        adder = nil;
        CHECK(deallocated == before + 1);

        __block long total = 0;
        void (^accumulate)(long) = ^(long value) {
          total += value;
        };
        void (^copy)(long) = accumulate;
        accumulate(3);
        copy(4);
        CHECK(total == 7);

        Base* strong = [[Base alloc] initWithSeed:7];
        __weak Base* weak = strong;
        __weak Base* second = weak;
        CHECK(weak == strong && second == strong);
        strong = nil;
        CHECK(weak == nil && second == nil);
        CHECK(deallocated == before + 2);
    }
    return 0;
}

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
    int reflection = reflect_ivars(object);
    if (reflection != 0)
    {
        return reflection;
    }
    CHECK(object.value == 30);
    CHECK([object score] == 1035);
    CHECK([object doubled] == 2070);
    CHECK([object bonus] == 7);
    CHECK([object weight] == 2.5);
    CHECK([object rank] == 1);
    struct Quad quad = [object quadPlus:3];
    CHECK(quad.a == 5 && quad.b == 8 && quad.c == 11 && quad.d == -14);
    CHECK([object scale:1.5 by:4 plus:0.25] == 6.25);
    CHECK([object extended] == 105.5L);
    struct Pair pair = [object pair];
    CHECK(pair.first == 5 && pair.second == -5);
    struct Point point = [object point];
    CHECK(point.x == 5 && point.y == 0.25);
    _Complex long double spin = [object spin];
    CHECK(__real__ spin == 5.0L && __imag__ spin == 2.5L);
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
    // Darwin's messengers zero every return register for a nil receiver,
    // and compiled code relies on it for values that fit in registers.
    CHECK([missing extended] == 0);
    pair = [missing pair];
    CHECK(pair.first == 0 && pair.second == 0);
    point = [missing point];
    CHECK(point.x == 0 && point.y == 0);
    quad = [missing quadPlus:3];
    CHECK(quad.a == 0 && quad.b == 0 && quad.c == 0 && quad.d == 0);
    spin = [missing spin];
    CHECK(__real__ spin == 0 && __imag__ spin == 0);

    Base* fresh = [Base new];
    CHECK([fresh score] == 0);
    quad = [fresh quadPlus:2];
    CHECK(quad.a == 0 && quad.d == 6);
    int status = lifetime();
    if (status == 0)
    {
        status = foundation();
    }
    if (status == 0)
    {
        status = literals();
    }
    if (status == 0)
    {
        status = blocks_and_weak();
    }
    if (status == 0)
    {
        status = associations_and_locks();
    }
    return status;
}
