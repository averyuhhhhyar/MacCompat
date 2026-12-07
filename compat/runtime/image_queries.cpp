// SPDX-License-Identifier: GPL-3.0-or-later
#include "image_queries.hpp"

#include <logic_compat/byte_range.hpp>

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
constexpr usize minimum_page_size = 4096;

auto read_name(const char* address, Name& buffer) noexcept -> std::optional<std::string_view>
{
    // Darwin compares only the 16-byte Mach-O field. Never require a seventeenth byte.
    usize offset = 0;
    while (offset < buffer.size())
    {
        const uptr cursor = reinterpret_cast<uptr>(address) + offset;
        // A valid name may end on the last byte before an inaccessible page.
        const usize size =
            std::min(buffer.size() - offset, minimum_page_size - cursor % minimum_page_size);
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

bool write_bytes(iovec local, iovec remote) noexcept
{
    const int saved_errno = errno;
    const auto count = ::process_vm_writev(::getpid(), &local, 1, &remote, 1, 0);
    errno = saved_errno;
    return count == static_cast<ssize_t>(remote.iov_len);
}

template <typename T> bool write_result(T* destination, T value) noexcept
{
    static_assert(sizeof(T) <= minimum_page_size);
    const auto begin = reinterpret_cast<uptr>(destination);
    u64 last;
    if (add_overflows(begin, sizeof(T) - 1, last))
    {
        return false;
    }
    if (begin / minimum_page_size != last / minimum_page_size)
    {
        // A short write would expose half a result. Probe each page by writing its own byte
        // back before publishing either half. The caller owns the slot and its protections.
        for (const auto address : {begin, last})
        {
            const iovec byte{reinterpret_cast<void*>(address), 1};
            if (!write_bytes(byte, byte))
            {
                return false;
            }
        }
    }
    return write_bytes({&value, sizeof(T)}, {destination, sizeof(T)});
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
