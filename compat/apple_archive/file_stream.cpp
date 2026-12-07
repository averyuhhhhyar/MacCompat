// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/apple_archive/image.hpp>
#include <logic_compat/darwin/io.hpp>

#include <array>
#include <memory>
#include <new>

namespace logic_compat::apple_archive
{
namespace
{

struct FileStream
{
    i32 descriptor;
};

auto open_file(const char* path, i32 flags, u16 /*mode*/) noexcept -> FileStream*
{
    // MASearchKit opens its input with Darwin O_RDONLY. No writable streams yet.
    if (flags != 0)
    {
        return nullptr;
    }
    std::unique_ptr<FileStream> stream(new (std::nothrow) FileStream{});
    if (!stream)
    {
        return nullptr;
    }
    stream->descriptor = darwin::open_path(path, flags);
    return stream->descriptor < 0 ? nullptr : stream.release();
}

auto read(FileStream* stream, void* buffer, usize count) noexcept -> i64
{
    return darwin::read_descriptor(stream->descriptor, buffer, count);
}

auto close(FileStream* handle) noexcept -> i32
{
    std::unique_ptr<FileStream> stream(handle);
    return stream ? darwin::close_descriptor(stream->descriptor) : 0;
}

} // namespace

auto image() -> macho::HostImage
{
    static const std::array exports{
        macho::host_function("_AAFileStreamOpenWithPath", &open_file),
        macho::host_function("_AAByteStreamRead", &read),
        macho::host_function("_AAByteStreamClose", &close),
    };
    return {"/usr/lib/libAppleArchive.dylib", exports};
}

} // namespace logic_compat::apple_archive
