// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>
#include <stdint.h>

extern void* memcpy(void*, const void*, size_t);
extern void* memmove(void*, const void*, size_t);
extern void* memset(void*, int, size_t);
extern int memcmp(const void*, const void*, size_t);
extern void bzero(void*, size_t);
extern void memset_pattern16(void*, const void*, size_t);

enum
{
    capacity = 160,
    cases = 1024
};
static uint32_t state = 0x51c0ffeeU;

static uint32_t next_random(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static int check_copy(const unsigned char* before, const unsigned char* source, size_t to,
                      size_t from, size_t n)
{
    _Alignas(16) unsigned char actual[capacity];
    for (size_t i = 0; i < capacity; ++i)
        actual[i] = before[i];

    // A shared snapshot models memmove's temporary copy in either direction.
    void* result = source == before ? memmove(actual + to, actual + from, n)
                                    : memcpy(actual + to, source + from, n);
    if (result != actual + to)
        return 0;
    for (size_t i = 0; i < capacity; ++i)
    {
        unsigned char expected = i >= to && i < to + n ? source[from + (i - to)] : before[i];
        if (actual[i] != expected)
            return 0;
    }
    return 1;
}

static int matches_fill(const unsigned char* actual, const unsigned char* before, size_t to,
                        size_t n, const unsigned char* pattern, size_t width)
{
    for (size_t i = 0; i < capacity; ++i)
    {
        unsigned char expected = i >= to && i < to + n ? pattern[(i - to) % width] : before[i];
        if (actual[i] != expected)
            return 0;
    }
    return 1;
}

static int check_fills(const unsigned char* before, size_t to, size_t n,
                       const unsigned char* pattern, int value)
{
    _Alignas(16) unsigned char actual[capacity];
    for (size_t i = 0; i < capacity; ++i)
        actual[i] = before[i];

    const unsigned char byte = (unsigned char)value;
    if (memset(actual + to, value, n) != actual + to ||
        !matches_fill(actual, before, to, n, &byte, 1))
        return 4;
    memset_pattern16(actual + to, pattern, n);
    if (!matches_fill(actual, before, to, n, pattern, 16))
        return 5;
    bzero(actual + to, n);
    const unsigned char zero = 0;
    return matches_fill(actual, before, to, n, &zero, 1) ? 0 : 6;
}

static int check_comparison(const unsigned char* source, size_t from, size_t to, size_t n)
{
    _Alignas(16) unsigned char copy[capacity];
    const unsigned char* left = source + from;
    unsigned char* right = copy + to;
    for (size_t i = 0; i < n; ++i)
        right[i] = left[i];
    right[n] = left[n] ^ 0xff;
    if (memcmp(left, right, n) != 0)
        return 0;
    if (n != 0)
    {
        size_t first = next_random() % n;
        right[first] = left[first] ^ 0x80;
        int forward = memcmp(left, right, n);
        int reverse = memcmp(right, left, n);
        return left[first] < right[first] ? forward < 0 && reverse > 0 : forward > 0 && reverse < 0;
    }
    return 1;
}

int main(void)
{
    _Alignas(16) unsigned char before[capacity];
    _Alignas(16) unsigned char source[capacity];
    for (unsigned trial = 0; trial < cases; ++trial)
    {
        for (size_t i = 0; i < capacity; ++i)
        {
            before[i] = (unsigned char)next_random();
            source[i] = (unsigned char)next_random();
        }
        size_t n = trial % 16 == 0 ? 0 : next_random() % 65;
        size_t from = 1 + next_random() % 16;
        size_t to = 1 + next_random() % 16;
        size_t shift = n > 1 ? 1 + next_random() % (n - 1) : 1;
        if (!check_copy(before, source, to, from, n))
            return 1;
        if (!check_copy(before, before, from + shift, from, n))
            return 2;
        if (!check_copy(before, before, from, from + shift, n))
            return 3;
        int value = (int)(next_random() % 4096) - 2048;
        int error = check_fills(before, to, n, source + from, value);
        if (error)
            return error;
        if (!check_comparison(source, from, to, n))
            return 7;
    }
    return 0;
}
