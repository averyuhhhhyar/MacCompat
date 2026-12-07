// SPDX-License-Identifier: GPL-3.0-or-later
typedef __SIZE_TYPE__ size_type;

extern size_type strlen(const char*);
extern char* strcpy(char*, const char*);
extern char* strncpy(char*, const char*, size_type);
extern int strcmp(const char*, const char*);
extern int strncmp(const char*, const char*, size_type);
extern char* strchr(const char*, int);
extern char* strrchr(const char*, int);
extern char* strstr(const char*, const char*);
extern void* memchr(const void*, int, size_type);

enum
{
    capacity = 64
};

static size_type length(const unsigned char* s)
{
    size_type n = 0;
    while (s[n])
        ++n;
    return n;
}

static int compare(const unsigned char* a, const unsigned char* b, size_type limit)
{
    for (size_type i = 0; i < limit; ++i)
    {
        if (a[i] != b[i])
            return a[i] < b[i] ? -1 : 1;
        if (!a[i])
            break;
    }
    return 0;
}

static int sign(int result)
{
    return (result > 0) - (result < 0);
}

// The same independent byte oracle runs in the Mach-O guest and the native libFuzzer driver.
static int check(const unsigned char* data, size_type size)
{
    unsigned char a[capacity + 1] = {0}, b[capacity + 1] = {0};
    if (size < 4)
        return 0;
    size_type split = data[0] % (capacity + 1);
    size_type payload = size - 4;
    if (split > payload)
        split = payload;
    for (size_type i = 0; i < split; ++i)
        a[i] = data[4 + i];
    for (size_type i = 0; i < capacity && i < payload - split; ++i)
        b[i] = data[4 + split + i];
    const size_type n = length(a);
    // Include equal, prefix and interior-needle cases alongside independent byte strings.
    const unsigned char* needle = data[1] & 1 ? a + data[2] % (n + 1) : b;
    const size_type k = length(needle);
    const size_type limit = data[1] % (capacity + 1);
    const char* text = (const char*)a;
    const char* other = (const char*)needle;
    if (strlen(text) != n || sign(strcmp(text, other)) != compare(a, needle, capacity + 1) ||
        sign(strncmp(text, other, limit)) != compare(a, needle, limit))
        return 1;

    const int key = (int)data[3] - 256;
    const char *first = 0, *last = 0, *bounded = 0, *substring = 0;
    for (size_type i = 0; i <= n; ++i)
    {
        if (a[i] == (unsigned char)key)
        {
            if (!first)
                first = text + i;
            last = text + i;
        }
        if (!substring && k <= n - i && compare(a + i, needle, k) == 0)
            substring = text + i;
    }
    for (size_type i = 0; i < limit; ++i)
    {
        if (a[i] == (unsigned char)key)
        {
            bounded = text + i;
            break;
        }
    }
    if (strchr(text, key) != first || strrchr(text, key) != last ||
        strstr(text, other) != substring || memchr(a, key, limit) != bounded)
        return 2;

    for (int bounded_copy = 0; bounded_copy <= 1; ++bounded_copy)
    {
        unsigned char buffer[capacity + 3];
        for (size_type i = 0; i < sizeof(buffer); ++i)
            buffer[i] = 0xa5;
        char* dst = (char*)buffer + 1;
        char* returned = bounded_copy ? strncpy(dst, text, limit) : strcpy(dst, text);
        if (returned != dst || buffer[0] != 0xa5)
            return 3;
        const size_type written = bounded_copy ? limit : n + 1;
        for (size_type i = 0; i < sizeof(buffer) - 1; ++i)
        {
            const unsigned char expected = i >= written ? 0xa5 : i < n ? a[i] : 0;
            if (buffer[i + 1] != expected)
                return 4;
        }
    }
    return 0;
}

#ifdef LIBSYSTEM_FUZZ
int LLVMFuzzerTestOneInput(const unsigned char* data, size_type size)
{
    if (check(data, size))
        __builtin_trap();
    return 0;
}
#else
static unsigned next(unsigned* state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

int main(void)
{
    unsigned state = 0x73154ab9U;
    for (unsigned trial = 0; trial < 8192; ++trial)
    {
        unsigned char input[4 + capacity * 2];
        const size_type size = 4 + next(&state) % (sizeof(input) - 3);
        for (size_type i = 0; i < size; ++i)
            input[i] = (unsigned char)next(&state);
        int error = check(input, size);
        if (error)
            return error;
    }
    return 73;
}
#endif
