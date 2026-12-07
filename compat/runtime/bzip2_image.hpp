// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

#include <array>
#include <cstddef>
#include <type_traits>

#define BZ_NO_STDIO
#include <bzlib.h>
#undef BZ_NO_STDIO

namespace logic_compat::runtime
{

inline auto bzip2_image() -> macho::HostImage
{
    // The caller supplies the Intel 1.0.6 bz_stream, including its allocator callbacks.
    static_assert(sizeof(int) == 4 && sizeof(bz_stream) == 80 && alignof(bz_stream) == 8);
#define CHECK_FIELD(name, offset, type)                                                            \
    static_assert(offsetof(bz_stream, name) == offset &&                                           \
                  std::is_same_v<decltype(bz_stream::name), type>)
    CHECK_FIELD(next_in, 0, char*);
    CHECK_FIELD(avail_in, 8, unsigned int);
    CHECK_FIELD(total_in_lo32, 12, unsigned int);
    CHECK_FIELD(total_in_hi32, 16, unsigned int);
    CHECK_FIELD(next_out, 24, char*);
    CHECK_FIELD(avail_out, 32, unsigned int);
    CHECK_FIELD(total_out_lo32, 36, unsigned int);
    CHECK_FIELD(total_out_hi32, 40, unsigned int);
    CHECK_FIELD(state, 48, void*);
    CHECK_FIELD(bzalloc, 56, void* (*)(void*, int, int));
    CHECK_FIELD(bzfree, 64, void (*)(void*, void*));
    CHECK_FIELD(opaque, 72, void*);
#undef CHECK_FIELD

    using macho::host_function;
    static const std::array symbols{
        host_function<int(bz_stream*, int, int, int)>("_BZ2_bzCompressInit", &BZ2_bzCompressInit),
        host_function<int(bz_stream*, int)>("_BZ2_bzCompress", &BZ2_bzCompress),
        host_function<int(bz_stream*)>("_BZ2_bzCompressEnd", &BZ2_bzCompressEnd),
        host_function<int(bz_stream*, int, int)>("_BZ2_bzDecompressInit", &BZ2_bzDecompressInit),
        host_function<int(bz_stream*)>("_BZ2_bzDecompress", &BZ2_bzDecompress),
        host_function<int(bz_stream*)>("_BZ2_bzDecompressEnd", &BZ2_bzDecompressEnd),
    };
    return {"/usr/lib/libbz2.1.0.dylib", symbols};
}

} // namespace logic_compat::runtime
