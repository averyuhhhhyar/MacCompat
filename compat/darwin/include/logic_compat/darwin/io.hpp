// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/types.hpp>

#include <cstdarg>

// The returned Darwin errno slot belongs to the calling host thread.
extern "C" [[nodiscard]] auto logic_compat_darwin_error() noexcept -> i32*;

// Uses a host descriptor. On failure returns -1 and sets Darwin errno.
extern "C" [[nodiscard]] auto logic_compat_darwin_write(i32 descriptor, const void* buffer,
                                                        usize length) noexcept -> i64;

namespace logic_compat::darwin
{

// Translate a failed host call to Darwin errno and restore the caller's host errno.
void finish_io_call(i32 saved_errno, bool failed) noexcept;

[[nodiscard]] auto read_descriptor(i32 descriptor, void* buffer, usize length) noexcept -> i64;

// Closes a host descriptor once. On failure returns -1 and sets Darwin errno.
[[nodiscard]] auto close_descriptor(i32 descriptor) noexcept -> i32;

// Writes the Intel Darwin 64-bit-inode statfs layout to guest memory.
[[nodiscard]] auto filesystem_status(const char* path, void* output) noexcept -> i32;

// The promoted mode argument is required only with Darwin O_CREAT.
[[nodiscard]] auto open_path(const char* path, i32 flags, ...) noexcept -> i32;

// An all-ones owner or group leaves that ID unchanged.
[[nodiscard]] auto change_descriptor_owner(i32 descriptor, u32 owner, u32 group) noexcept -> i32;

// Path-based xattrs map to Linux user.* and support only zero position and XATTR_NOFOLLOW.
// On failure returns -1 and sets Darwin errno.
[[nodiscard]] auto get_extended_attribute(const char* path, const char* name, void* value,
                                          usize size, u32 position, i32 options) noexcept -> i64;
[[nodiscard]] auto remove_extended_attribute(const char* path, const char* name,
                                             i32 options) noexcept -> i32;

[[nodiscard]] auto create_temporary_directory(char* path_template) noexcept -> char*;
[[nodiscard]] auto create_temporary_file(char* path_template, i32 suffix_length) noexcept -> i32;

// Writable pointer slots; the original Intel FILE objects retain their identity on reassignment.
extern void* standard_input_pointer;
extern void* standard_output_pointer;
extern void* standard_error_pointer;
// Close consumes a live handle even on error.
[[nodiscard]] auto open_stream(const char* path, const char* mode) noexcept -> void*;
[[nodiscard]] auto close_stream(void* stream) noexcept -> i32;
[[nodiscard]] auto stream_descriptor(void* stream) noexcept -> i32;
[[nodiscard]] auto read_stream(void* buffer, usize size, usize count, void* stream) noexcept
    -> usize;
[[nodiscard]] auto write_stream(const void* data, usize size, usize count, void* stream) noexcept
    -> usize;
[[nodiscard]] auto put_character(i32 character, void* stream) noexcept -> i32;
[[nodiscard]] auto get_character(void* stream) noexcept -> i32;
[[nodiscard]] auto unget_character(i32 character, void* stream) noexcept -> i32;
[[nodiscard]] auto read_stream_line(char** line, usize* capacity, void* stream) noexcept -> i64;
[[nodiscard]] auto flush_stream(void* stream) noexcept -> i32;
void lock_stream(void* stream) noexcept;
void unlock_stream(void* stream) noexcept;
[[nodiscard]] auto put_string(const char* text, void* stream) noexcept -> i32;
[[nodiscard]] auto put_line(const char* text) noexcept -> i32;
[[nodiscard]] auto put_stdout_character(i32 character) noexcept -> i32;
// Narrow character, string and integer diagnostics using the Intel variadic ABI.
[[nodiscard]] auto print_stdout(const char* format, ...) noexcept -> i32;
[[nodiscard]] auto vprint_stdout(const char* format, std::va_list arguments) noexcept -> i32;
[[nodiscard]] auto print_stream(void* stream, const char* format, ...) noexcept -> i32;
[[nodiscard]] auto vprint_stream(void* stream, const char* format, std::va_list arguments) noexcept
    -> i32;
// Bounded formatting returns the untruncated length. Unsupported formats fail with Darwin EINVAL
// before consuming arguments and leave an empty string when size is nonzero.
[[nodiscard]] auto print_string(char* buffer, usize size, const char* format, ...) noexcept -> i32;
[[nodiscard]] auto vprint_string(char* buffer, usize size, const char* format,
                                 std::va_list arguments) noexcept -> i32;
[[nodiscard]] auto print_allocated_string(char** result, const char* format, ...) noexcept -> i32;
// Same supported conversions. The caller frees a successful result; failure stores null.
[[nodiscard]] auto print_allocated_string(char** result, const char* format, ...) noexcept -> i32;
[[nodiscard]] auto vprint_allocated_string(char** result, const char* format,
                                           std::va_list arguments) noexcept -> i32;
// syslog$DARWIN_EXTSN for unqualified priorities and the supported bounded formatter conversions.
void syslog_ext(i32 priority, const char* format, ...) noexcept;
[[nodiscard]] auto stream_error(void* stream) noexcept -> i32;
[[nodiscard]] auto stream_eof(void* stream) noexcept -> i32;
void clear_stream_error(void* stream) noexcept;
[[nodiscard]] auto seek_stream(void* stream, i64 offset, i32 origin) noexcept -> i32;
[[nodiscard]] auto tell_stream(void* stream) noexcept -> i64;
void rewind_stream(void* stream) noexcept;

[[nodiscard]] auto scan_string(const char* input, const char* format, ...) noexcept -> i32;

} // namespace logic_compat::darwin
