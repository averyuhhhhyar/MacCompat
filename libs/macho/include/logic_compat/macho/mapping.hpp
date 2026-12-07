// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

#include <memory>

namespace logic_compat::macho
{

namespace detail
{
class ImageStager;
class GraphBinder;
class IntelTlvStorage;
} // namespace detail

enum class MappingMode
{
    raw,
    chained_rebases
};

class MappedImage
{
  public:
    ~MappedImage();
    MappedImage(MappedImage&& other) noexcept;
    MappedImage& operator=(MappedImage&& other) noexcept;
    MappedImage(const MappedImage&) = delete;
    MappedImage& operator=(const MappedImage&) = delete;

    // The reservation can include inaccessible pages. Only access addresses with
    // the appropriate initial segment permissions; pointers borrow this image.
    [[nodiscard]] std::byte* host_base() const noexcept
    {
        return base_;
    }
    [[nodiscard]] std::uint64_t guest_base() const noexcept
    {
        return guest_base_;
    }
    [[nodiscard]] std::size_t size() const noexcept
    {
        return size_;
    }

  private:
    friend class detail::ImageStager;
    friend class detail::GraphBinder;
    MappedImage(std::byte* base, std::uint64_t guest_base, std::size_t size) noexcept;
    void unmap() noexcept;

    std::byte* base_;
    std::uint64_t guest_base_;
    std::size_t size_;
    std::unique_ptr<detail::IntelTlvStorage> tlv_storage_;
};

// Copies the selected Intel image into an anonymous reservation. Does not bind,
// relocate or invoke the image. The result is independent of the input buffer.
[[nodiscard]] std::expected<MappedImage, ParseError> map_image(const std::vector<std::byte>& bytes);

// Chained-rebase mode requires a supported LC_DYLD_CHAINED_FIXUPS payload and
// rejects imports and bind entries. Relocated pointers refer to this mapping.
[[nodiscard]] std::expected<MappedImage, ParseError> map_image(const std::vector<std::byte>& bytes,
                                                               MappingMode mode);

} // namespace logic_compat::macho
