// SPDX-License-Identifier: GPL-3.0-or-later
#include "image_queries.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>

#include <sys/uio.h>
#include <unistd.h>

namespace logic_compat::runtime
{
namespace
{
using Name = std::array<char, 16>;

auto read_name(const char* address, Name& buffer) noexcept -> std::optional<std::string_view>
{
    // Darwin compares only the 16-byte Mach-O field. Never require a seventeenth byte.
    usize offset = 0;
    while (offset < buffer.size())
    {
        const uptr cursor = reinterpret_cast<uptr>(address) + offset;
        // A valid name may end on the last byte before an inaccessible page.
        constexpr usize page = 4096;
        const usize size = std::min(buffer.size() - offset, page - cursor % page);
        iovec local{buffer.data() + offset, size}, remote{reinterpret_cast<void*>(cursor), size};
        const int saved_errno = errno;
        const auto count = ::process_vm_readv(::getpid(), &local, 1, &remote, 1, 0);
        errno = saved_errno;
        if (count != static_cast<ssize_t>(size))
        {
            return std::nullopt;
        }
        const auto length = ::strnlen(buffer.data() + offset, size);
        if (length != size)
        {
            return std::string_view(buffer.data(), offset + length);
        }
        offset += size;
    }
    return std::string_view(buffer.data(), buffer.size());
}

template <typename T> bool write_result(T* destination, T value) noexcept
{
    iovec local{&value, sizeof(T)}, remote{destination, sizeof(T)};
    const int saved_errno = errno;
    const auto count = ::process_vm_writev(::getpid(), &local, 1, &remote, 1, 0);
    errno = saved_errno;
    return count == sizeof(T);
}
} // namespace

std::byte* query_section(const macho::BoundGraph& graph, const void* header, const char* segment,
                         const char* section, u64* size) noexcept
{
    Name segment_buffer, section_buffer;
    const auto seg = read_name(segment, segment_buffer);
    const auto sect = read_name(section, section_buffer);
    if (seg && sect && size)
    {
        const auto data = graph.section_data(header, *seg, *sect);
        if (data && write_result(size, u64{data->size()}))
        {
            return data->data();
        }
    }
    return nullptr;
}

int query_address(const macho::BoundGraph& graph, const void* address,
                  macho::ImageAddressInfo* info) noexcept
{
    static_assert(sizeof(macho::ImageAddressInfo) == 32);
    const auto result = graph.address_info(address);
    return result && info && write_result(info, *result);
}
} // namespace logic_compat::runtime
