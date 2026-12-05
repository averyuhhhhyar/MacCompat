// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <filesystem>
#include <string>

namespace logic_compat::runtime
{

template <typename Function> macho::HostSymbol function(std::string_view name, Function* target)
{
    return {name, reinterpret_cast<std::uintptr_t>(target), 0};
}

[[nodiscard]] macho::HostImage security_image();
[[nodiscard]] macho::HostImage service_management_image();
[[nodiscard]] macho::HostImage application_services_image();

void append_os_log_exports(std::vector<macho::HostSymbol>& symbols);
[[nodiscard]] void* guest_dlsym(void* handle, const char* symbol) noexcept;

void set_guest_process_display_name(std::string name);

// The canonical path NSApplicationMain uses to find the bundle.
void set_main_executable(const std::filesystem::path& path);

// Called once before any image is registered. argv[0] names the guest
// executable; Foundation must report these arguments, not the launcher's.
void prepare_guest_process(int argc, char** argv);

} // namespace logic_compat::runtime
