// SPDX-License-Identifier: GPL-3.0-or-later
typedef unsigned long size_t;
extern void* mmap(void*, size_t, int, int, int, long long);
extern int munmap(void*, size_t);
extern int mprotect(void*, size_t, int);
extern int* __error(void);
extern int open(const char*, int, ...);
extern int close(int);

enum
{
    page = 4096,
    pages = 8,
    private_anon = 0x1002,
    rw = 3,
    hole = -1
};
#define FAILED ((void*)-1L)
#define CHECK(test)                                                                                \
    do                                                                                             \
    {                                                                                              \
        if (!(test))                                                                               \
            return __LINE__;                                                                       \
    } while (0)

__attribute__((section("__DATA,swift5_backtrace"),
               aligned(page))) static unsigned char backtrace[0x10000] = {1};
_Alignas(page) static unsigned char ordinary[page];

#ifdef OBSERVE
extern int observe_pages(void*, const int*, int);
extern void* observe_teardown(void*, void*);
extern void place_next_page(void*);
#endif

static unsigned int next(unsigned int* state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

static int transitions(int bounded)
{
    unsigned int seed = 0x912f7bU;
    for (int epoch = 0; epoch < 32; ++epoch)
    {
        int model[pages];
        unsigned char values[pages];
        unsigned char* region = mmap(0, page * pages - 5, rw, private_anon, -1, 0);
        CHECK(region != FAILED);
        for (int i = 0; i < pages; ++i)
        {
            model[i] = rw;
            values[i] = 0;
        }
        for (int step = 0; step < 24; ++step)
        {
            int first = (int)(next(&seed) % pages);
            int count = 1 + (int)(next(&seed) % (unsigned int)(pages - first));
            const int release = next(&seed) % 5 == 0;
            const int protection = (int)(next(&seed) % 3);
            const int requested = protection == 2 ? rw : protection;
            int live = 1;
            for (int i = first; i < first + count; ++i)
                live &= model[i] != hole;
            if (bounded || live)
            {
                *__error() = 87;
                void* start = region + first * page;
                size_t length = (size_t)count * page - step;
                const int result =
                    release ? munmap(start, length) : mprotect(start, length, requested);
                CHECK(result == (live ? 0 : -1));
                CHECK(*__error() == (live ? 87 : (release ? 22 : 12)));
                if (live)
                {
                    for (int i = first; i < first + count; ++i)
                        model[i] = release ? hole : requested;
                }
            }
#ifdef OBSERVE
            CHECK(observe_pages(region, model, pages));
#endif
            for (int i = 0; i < pages; ++i)
            {
                if (model[i] > 0)
                    CHECK(region[i * page] == values[i]);
                if (model[i] == rw)
                    region[i * page] = ++values[i];
            }
        }
        for (int i = 0; i < pages; ++i)
        {
            if (model[i] != hole)
                CHECK(munmap(region + i * page, page) == 0);
            model[i] = hole;
        }
#ifdef OBSERVE
        CHECK(observe_pages(region, model, pages));
#endif
    }
    return 0;
}

int main(int argc, char** argv)
{
    const int bounded = argc == 1 || argv[1][0] != 'r';
    *__error() = 87;
    unsigned char* stack = mmap(0, 0x20000, rw, private_anon, -1, 0);
    CHECK(stack != FAILED && *__error() == 87);
    for (size_t i = 0; i < 0x20000; ++i)
        CHECK(stack[i] == 0);
    stack[0x1ffff] = 29;
    CHECK(mprotect(stack + page, 1, 0) == 0 && mprotect(stack + page, page, rw) == 0);
    CHECK(stack[0x1ffff] == 29);
    CHECK(munmap(stack, 0x20000) == 0 && *__error() == 87);
    const int status = transitions(bounded);
    if (status)
        return status;

    backtrace[0] = 23;
    CHECK(mprotect(backtrace, 0x4000, 1) == 0 && mprotect(backtrace + 0x4000, 0x8000, 1) == 0 &&
          mprotect(backtrace + 0xc000, 0x4000, 1) == 0 && backtrace[0] == 23);
    CHECK(mmap(0, 0, rw, private_anon, -1, 0) == FAILED && *__error() == 22);
    // Larger than an Intel user address space, without overflowing the page rounding.
    CHECK(mmap(0, 1UL << 60, 1, private_anon, -1, 0) == FAILED && *__error() == 12);
    if (bounded)
    {
        const int flags[] = {0, 2, 0x22, 0x1001, 0x1012, 0x1802};
        for (size_t i = 0; i < sizeof(flags) / sizeof(*flags); ++i)
            CHECK(mmap(0, page, rw, flags[i], -1, 0) == FAILED && *__error() == 22);
        CHECK(mmap(ordinary, page, rw, private_anon | 0x10, -1, 0) == FAILED && *__error() == 22);
        CHECK(mmap(ordinary, page, rw, private_anon, -1, 0) == FAILED && *__error() == 22);
        CHECK(mmap(0, page, rw, private_anon, 7, 0) == FAILED && *__error() == 22);
        CHECK(mmap(0, page, rw, private_anon, -1, 1) == FAILED && *__error() == 22);
        CHECK(mmap(0, page, 7, private_anon, -1, 0) == FAILED && *__error() == 22);
        CHECK(mmap(0, page, 2, private_anon, -1, 0) == FAILED && *__error() == 22);
        CHECK(mprotect(ordinary, page, 0) == -1 && *__error() == 12);
        CHECK(munmap(ordinary, page) == -1 && *__error() == 22);
        ordinary[0] = 17;
        CHECK(mprotect(backtrace, page, rw) == -1 && *__error() == 13);
        CHECK(mprotect(backtrace, sizeof(backtrace) + 1, 1) == -1 && *__error() == 12);
        CHECK(munmap(backtrace, page) == -1 && *__error() == 22);
        CHECK(mprotect(ordinary + 1, page, 1) == -1 && *__error() == 22);
        CHECK(mprotect(ordinary, (size_t)-1, 1) == -1 && *__error() == 22);
        CHECK(munmap(ordinary, 0) == -1 && *__error() == 22);
        int fd = open("/dev/null", 0);
        CHECK(fd >= 0);
        int rejected = mmap(0, page, 1, 2, fd, 0) == FAILED && *__error() == 22;
        CHECK(close(fd) == 0 && rejected);
    }
#ifdef OBSERVE
    int readonly[16];
    for (int i = 0; i < 16; ++i)
        readonly[i] = 1;
    CHECK(observe_pages(backtrace, readonly, 16));
    unsigned char* adjacent = mmap(0, 3 * page, rw, private_anon, -1, 0);
    CHECK(adjacent != FAILED && munmap(adjacent + page, page) == 0);
    CHECK(mprotect(adjacent, 3 * page, 1) == -1 && *__error() == 12);
    place_next_page(adjacent + page);
    CHECK(mmap(0, page, 0, private_anon, -1, 0) == adjacent + page);
    CHECK(mprotect(adjacent, 3 * page, 1) == 0 && observe_pages(adjacent, readonly, 3));
    CHECK(munmap(adjacent, 3 * page) == 0);
    const int gone[] = {hole, hole, hole};
    CHECK(observe_pages(adjacent, gone, 3));
    // Leave a split allocation for launch teardown, including on guest failure.
    unsigned char* pending = mmap(0, 3 * page, rw, private_anon, -1, 0);
    CHECK(pending != FAILED && munmap(pending + page, page) == 0);
    unsigned char* host = observe_teardown(pending, backtrace);
    CHECK(host != FAILED && mprotect(host, page, 0) == -1 && *__error() == 12);
    CHECK(munmap(host, page) == -1 && *__error() == 22 && *host == 31);
    CHECK(mprotect(pending, page, 5) == -1 && *__error() == 22);
    CHECK(mprotect(pending, 3 * page, 0) == -1 && *__error() == 12);
    CHECK(munmap(pending, 3 * page) == -1 && *__error() == 22);
    if (argc == 2 && argv[1][0] == 'e')
        return 19;
#endif
    return 0;
}
