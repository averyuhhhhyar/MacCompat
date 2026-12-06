// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/inspector.hpp>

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

struct SymbolTable
{
    u32 symbol_offset;
    u32 symbol_count;
    u32 string_offset;
    u32 string_size;
};

struct ImageSource
{
    // Only the selected slice is retained. Inspection offsets still refer to the container.
    std::vector<std::byte> slice;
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
