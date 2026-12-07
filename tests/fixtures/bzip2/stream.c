// SPDX-License-Identifier: GPL-3.0-or-later
#define BZ_NO_STDIO
#include "bzlib.h"

extern long write(int fd, const void* bytes, unsigned long count);
extern void* malloc(unsigned long bytes);
extern void free(void* pointer);
#ifdef __APPLE__
extern int* __error(void);
#define errno (*__error())
#else
#include <errno.h>
#endif

_Static_assert(sizeof(bz_stream) == 80, "Intel LP64 bz_stream");
_Static_assert(_Alignof(bz_stream) == 8, "Intel LP64 bz_stream alignment");

struct allocator
{
    int allocations;
    int frees;
    int fail_at;
};

static struct allocator encoder;
static struct allocator decoder;

static void* allocate(void* opaque, int items, int size)
{
    struct allocator* owner = opaque;
    if ((owner != &encoder && owner != &decoder) || items <= 0 || size <= 0 ||
        owner->allocations + 1 == owner->fail_at)
    {
        return 0;
    }
    void* bytes = malloc((unsigned long)items * (unsigned int)size);
    if (bytes)
    {
        ++owner->allocations;
    }
    return bytes;
}

static void release(void* opaque, void* bytes)
{
    struct allocator* owner = opaque;
    if ((owner == &encoder || owner == &decoder) && bytes)
    {
        ++owner->frees;
        free(bytes);
    }
}

static bz_stream new_stream(struct allocator* owner)
{
    bz_stream stream = {0};
    if (owner)
    {
        stream.bzalloc = allocate;
        stream.bzfree = release;
        stream.opaque = owner;
    }
    return stream;
}

static char plain[4093];
static char packed[8192];
static char restored[sizeof(plain) + 1];

static unsigned int smaller(unsigned int a, unsigned int b)
{
    return a < b ? a : b;
}

static int compress_input(unsigned int* packed_size, struct allocator* owner)
{
    bz_stream stream = new_stream(owner);
    if (BZ2_bzCompressInit(&stream, 1, 0, 0) != BZ_OK)
    {
        return 11;
    }
    int result = 12;
    int status;
    do
    {
        if (stream.total_out_lo32 >= sizeof(packed))
        {
            break;
        }
        unsigned int previous_in = stream.total_in_lo32;
        unsigned int previous_out = stream.total_out_lo32;
        unsigned int remaining = sizeof(plain) - previous_in;
        stream.next_in = plain + previous_in;
        stream.avail_in = smaller(remaining, owner ? 67 : 53);
        stream.next_out = packed + previous_out;
        stream.avail_out = smaller(sizeof(packed) - previous_out, owner ? 11 : 17);
        status = BZ2_bzCompress(&stream, remaining ? BZ_RUN : BZ_FINISH);
        if (status == BZ_STREAM_END && stream.total_in_lo32 == sizeof(plain) &&
            stream.total_in_hi32 == 0 && stream.total_out_hi32 == 0 &&
            stream.total_out_lo32 <= sizeof(packed))
        {
            *packed_size = stream.total_out_lo32;
            result = 0;
            break;
        }
        if (status != (remaining ? BZ_RUN_OK : BZ_FINISH_OK) ||
            (previous_in == stream.total_in_lo32 && previous_out == stream.total_out_lo32))
        {
            break;
        }
    } while (stream.total_in_lo32 <= sizeof(plain));
    return BZ2_bzCompressEnd(&stream) == BZ_OK ? result : 13;
}

static int restore_input(unsigned int packed_size, int expected, struct allocator* owner)
{
    bz_stream stream = new_stream(owner);
    if (BZ2_bzDecompressInit(&stream, 0, 0) != BZ_OK)
    {
        return 21;
    }
    int result = 22;
    while (stream.total_in_lo32 <= packed_size && stream.total_out_lo32 < sizeof(restored))
    {
        unsigned int previous_in = stream.total_in_lo32;
        unsigned int previous_out = stream.total_out_lo32;
        stream.next_in = packed + previous_in;
        stream.avail_in = smaller(packed_size - previous_in, owner ? 7 : 13);
        stream.next_out = restored + previous_out;
        stream.avail_out = smaller(sizeof(restored) - previous_out, owner ? 23 : 19);
        int status = BZ2_bzDecompress(&stream);
        if (status == expected)
        {
            if (expected == BZ_DATA_ERROR_MAGIC ||
                (stream.total_in_lo32 == packed_size && stream.total_out_lo32 == sizeof(plain) &&
                 stream.total_in_hi32 == 0 && stream.total_out_hi32 == 0))
            {
                result = 0;
            }
            break;
        }
        if (status != BZ_OK ||
            (previous_in == stream.total_in_lo32 && previous_out == stream.total_out_lo32))
        {
            break;
        }
    }
    return BZ2_bzDecompressEnd(&stream) == BZ_OK ? result : 23;
}

int main(int argc, char** argv)
{
    (void)argv;
    int custom = argc > 1;
    errno = 79;
    for (unsigned int i = 0; i < sizeof(plain); ++i)
    {
        plain[i] = (char)((i / 11 + i % 7) & 255);
    }
    bz_stream invalid = {0};
    if (BZ2_bzCompressInit(&invalid, 0, 0, 0) != BZ_PARAM_ERROR)
    {
        return 10;
    }
    unsigned int packed_size = 0;
    int result = compress_input(&packed_size, custom ? &encoder : 0);
    if (result != 0)
    {
        return result;
    }
    result = restore_input(packed_size, BZ_STREAM_END, custom ? &decoder : 0);
    if (result != 0)
    {
        return result;
    }
    for (unsigned int i = 0; i < sizeof(plain); ++i)
    {
        if (restored[i] != plain[i])
        {
            return 30;
        }
    }
    packed[0] ^= 1;
    result = restore_input(packed_size, BZ_DATA_ERROR_MAGIC, custom ? &decoder : 0);
    packed[0] ^= 1;
    if (result != 0)
    {
        return result;
    }
    if (custom)
    {
        if (!encoder.allocations || encoder.allocations != encoder.frees || !decoder.allocations ||
            decoder.allocations != decoder.frees)
        {
            return 32;
        }
        // Deny the second compressor allocation; the library must release the first one.
        encoder.fail_at = encoder.allocations + 2;
        bz_stream denied = new_stream(&encoder);
        if (BZ2_bzCompressInit(&denied, 1, 0, 0) != BZ_MEM_ERROR ||
            encoder.allocations != encoder.fail_at - 1 || encoder.allocations != encoder.frees)
        {
            return 33;
        }
    }
    if (errno != 79)
    {
        return 34;
    }
    return write(1, packed, packed_size) == (long)packed_size ? 73 : 31;
}
