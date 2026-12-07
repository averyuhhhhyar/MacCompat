// SPDX-License-Identifier: GPL-3.0-or-later
typedef __SIZE_TYPE__ size_type;
typedef struct GuestStream GuestStream;
extern void* malloc(size_type);
extern void* calloc(size_type, size_type);
extern void* realloc(void*, size_type);
extern void free(void*);
extern void* aligned_alloc(size_type, size_type);
extern GuestStream* fopen(const char*, const char*);
extern int fclose(GuestStream*);
extern int fileno(GuestStream*);
extern size_type fwrite(const void*, size_type, size_type, GuestStream*);
extern size_type fread(void*, size_type, size_type, GuestStream*);
extern int fseek(GuestStream*, long, int);
extern long ftell(GuestStream*);
extern void rewind(GuestStream*);

static unsigned state = 0x4b89d11U;

static unsigned next(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

static int allocation(void)
{
    const size_type size = 1 + next() % 257;
    const size_type resized = next() % 513;
    const unsigned salt = next();
    const int zeroed = (int)(next() & 1);
    unsigned char* p = zeroed ? calloc(size, 1) : malloc(size);
    if (!p)
        return 10;
    for (size_type i = 0; i < size; ++i)
    {
        if (zeroed && p[i])
        {
            free(p);
            return 11;
        }
        p[i] = (unsigned char)(i + salt);
    }
    unsigned char* q = realloc(p, resized);
    if (!q)
    {
        // Darwin provides a minimum allocation for size zero; the old pointer's lifetime
        // on that path is deliberately not assumed after an unexpected null return.
        if (resized)
            free(p);
        return 12;
    }
    int error = 0;
    for (size_type i = 0; i < size && i < resized; ++i)
        if (q[i] != (unsigned char)(i + salt))
            error = 13;
    free(q);
    const size_type alignment = (size_type)8 << (next() % 7);
    const size_type bytes = alignment * (1 + next() % 4);
    unsigned char* block = aligned_alloc(alignment, bytes);
    if (!block)
        return 14;
    if ((__UINTPTR_TYPE__)block % alignment)
        error = 15;
    block[bytes - 1] = (unsigned char)salt;
    free(block);
    return error;
}

static int stream_round_trip(const char* path)
{
    unsigned char original[128], readback[130];
    const size_type size = 1 + next() % sizeof(original);
    for (size_type i = 0; i < size; ++i)
        original[i] = (unsigned char)next();
    GuestStream* f = fopen(path, "wb");
    if (!f)
        return 20;
    int error = 0;
    if (fileno(f) < 0 || fwrite(original, 1, size, f) != size || ftell(f) != (long)size)
        error = 21;
    if (fclose(f) || error)
        return 21;
    f = fopen(path, "rb");
    if (!f)
        return 20;
    const size_type start = next() % (size + 1);
    const size_type unit = 1 + next() % 5;
    const size_type count = (size - start) / unit;
    for (size_type i = 0; i < sizeof(readback); ++i)
        readback[i] = 0xa5;
    if (fileno(f) < 0 || fseek(f, (long)start, 0) || fread(readback + 1, unit, count, f) != count ||
        ftell(f) != (long)(start + unit * count))
        error = 21;
    for (size_type i = 0; i < sizeof(readback); ++i)
    {
        const unsigned char expected = i && i <= unit * count ? original[start + i - 1] : 0xa5;
        if (readback[i] != expected)
            error = 22;
    }
    rewind(f);
    if (ftell(f) || fread(readback, 1, 1, f) != 1 || readback[0] != original[0])
        error = 23;
    if (fclose(f))
        error = 24;
    return error;
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 1;
    for (unsigned i = 0; i < 1024; ++i)
    {
        int error = allocation();
        if (!error && i % 8 == 0)
            error = stream_round_trip(argv[1]);
        if (error)
            return error;
    }
    return 73;
}
