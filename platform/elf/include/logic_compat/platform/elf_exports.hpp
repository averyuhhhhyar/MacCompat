// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace logic_compat::platform
{

// Names of the functions and data objects a native shared library exports
// with default visibility. Empty if the file cannot be read as 64-bit ELF.
[[nodiscard]] auto elf_exported_symbols(const std::filesystem::path& library)
    -> std::vector<std::string>;

class NativeLibrary
{
  public:
    // Acquires a reference to an already loaded library; aborts if it is absent.
    explicit NativeLibrary(const char* soname) noexcept;
    ~NativeLibrary();

    NativeLibrary(const NativeLibrary&) = delete;
    NativeLibrary& operator=(const NativeLibrary&) = delete;

    // Returns zero for a symbol not defined by this library.
    [[nodiscard]] std::uintptr_t own_export(const char* name) const noexcept;
    [[nodiscard]] auto exported_symbols() const -> std::vector<std::string>;

  private:
    void* handle_;
    std::uintptr_t base_;
    const char* path_;
};

} // namespace logic_compat::platform
