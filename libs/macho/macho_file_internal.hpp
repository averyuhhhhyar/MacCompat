// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

#include <memory>
#include <span>
#include <system_error>

namespace logic_compat::macho::detail
{

class FileDescriptor
{
  public:
    explicit FileDescriptor(int fd = -1) noexcept : fd_(fd)
    {
    }
    ~FileDescriptor();
    FileDescriptor(FileDescriptor&& other) noexcept;
    FileDescriptor& operator=(FileDescriptor&& other) noexcept;

    [[nodiscard]] int get() const noexcept
    {
        return fd_;
    }

  private:
    int fd_;
};

struct SymbolGroups
{
    u32 local_start;
    u32 local_count;
    u32 external_start;
    u32 external_count;
};

struct SymbolTable
{
    u32 symbol_offset;
    u32 symbol_count;
    u32 string_offset;
    u32 string_size;
    SymbolGroups groups{};
};

// Source budgets count available byte elements; a fixed array has no spare capacity.
class SourceBytes
{
  public:
    SourceBytes() = default;
    explicit SourceBytes(usize size)
        : bytes_(std::make_unique_for_overwrite<std::byte[]>(size)), size_(size)
    {
    }

    [[nodiscard]] usize size() const noexcept
    {
        return bytes_ ? size_ : 0;
    }

    [[nodiscard]] auto view() const noexcept -> std::span<const std::byte>
    {
        return {bytes_.get(), size()};
    }

    [[nodiscard]] auto writable() noexcept -> std::span<std::byte>
    {
        return {bytes_.get(), size()};
    }

  private:
    std::unique_ptr<std::byte[]> bytes_;
    usize size_ = 0;
};

struct ImageSource
{
    // Only the selected slice is retained. Inspection offsets still refer to the container.
    SourceBytes slice;
    Inspection inspection;
    SymbolTable symbols;
};

// Covers the file length, every container/header read, and the selected slice.
using SourceDigest = std::array<unsigned char, 32>;

[[nodiscard]] auto open_source_directory(const std::filesystem::path& canonical_path)
    -> std::expected<FileDescriptor, ParseError>;
[[nodiscard]] auto open_file_metadata(const std::filesystem::path& path)
    -> std::expected<FileDescriptor, std::error_code>;
[[nodiscard]] auto descriptor_path(const FileDescriptor& file) -> std::filesystem::path;
[[nodiscard]] auto open_image_file(const FileDescriptor& directory,
                                   const std::filesystem::path& canonical_relative_path,
                                   const FileDescriptor* discovered = nullptr)
    -> std::expected<FileDescriptor, ParseError>;
[[nodiscard]] auto read_image_source(const FileDescriptor& file, Options options,
                                     std::optional<u64> graph_slice_budget = std::nullopt,
                                     SourceDigest* digest = nullptr,
                                     std::optional<u64> expected_slice_size = std::nullopt)
    -> std::expected<ImageSource, ParseError>;

[[nodiscard]] auto fingerprint_range(std::span<const std::byte> bytes, u64 offset)
    -> std::expected<SourceDigest, ParseError>;
[[nodiscard]] auto read_verified_range(const FileDescriptor& file, u64 offset,
                                       std::span<std::byte> destination,
                                       const SourceDigest& expected, usize verified_prefix)
    -> std::expected<void, ParseError>;

} // namespace logic_compat::macho::detail
