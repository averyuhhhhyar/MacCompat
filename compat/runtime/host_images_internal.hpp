// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <filesystem>

namespace logic_compat::runtime
{

template <typename Function> macho::HostSymbol function(std::string_view name, Function* target)
{
    return macho::host_function(name, target);
}

[[nodiscard]] void* guest_dlopen(const char* path, int mode) noexcept;
[[nodiscard]] int guest_dlclose(void* handle) noexcept;
[[nodiscard]] char* guest_dlerror() noexcept;
[[nodiscard]] void* guest_dlsym(void* handle, const char* symbol) noexcept;

// The canonical path NSApplicationMain uses to find the bundle.
void set_main_executable(const std::filesystem::path& path);

// Called once before any image is registered. argv[0] names the guest
// executable; Foundation must report these arguments, not the launcher's.
void prepare_guest_process(int argc, char** argv);

} // namespace logic_compat::runtime
