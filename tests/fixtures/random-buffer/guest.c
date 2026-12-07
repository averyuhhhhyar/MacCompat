// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>

extern void arc4random_buf(void* buffer, size_t length);
extern unsigned int arc4random(void);
extern int* __error(void);
_Static_assert(sizeof(unsigned int) == 4, "Intel Darwin random word");
_Static_assert(sizeof(size_t) == 8, "Intel Darwin buffer length");

_Alignas(8) static struct
{
    unsigned char front;
    unsigned char seed0[8];
    unsigned char gap;
    unsigned char seed1[8];
    unsigned char middle;
    unsigned char payload[257];
    unsigned char end;
} sample = {.front = 0xa1, .gap = 0xa2, .middle = 0xa3, .end = 0xa4};
static int seeded;

__attribute__((constructor)) static void seed(void)
{
    arc4random_buf(sample.seed0, sizeof(sample.seed0));
    arc4random_buf(sample.seed1, sizeof(sample.seed1));
    seeded = 1;
}

static int filled(const unsigned char* bytes, size_t length, unsigned char value)
{
    for (size_t i = 0; i < length; ++i)
    {
        if (bytes[i] != value)
        {
            return 0;
        }
    }
    return 1;
}

int main(int argc, char** argv)
{
    (void)argv;
    *__error() = 79;
    const unsigned long random_word = arc4random();
    arc4random_buf(&sample.front, 0);
    arc4random_buf(sample.payload, sizeof(sample.payload));
    if (!seeded || sample.front != 0xa1 || sample.gap != 0xa2 || sample.middle != 0xa3 ||
        sample.end != 0xa4 || *__error() != 79)
    {
        return 1;
    }
    // The test host fills each range with its one-based call number.
    if (argc == 2 &&
        !(random_word == 0xfedcba98UL && filled(sample.seed0, sizeof(sample.seed0), 1) &&
          filled(sample.seed1, sizeof(sample.seed1), 2) &&
          filled(sample.payload, sizeof(sample.payload), 4)))
    {
        return 2;
    }
    return 0;
}
