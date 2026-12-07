// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/host_image.hpp>

#include <array>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace logic_compat::runtime
{

// Intel dyld's fifth initializer argument. Only the header is a direct pointer.
struct ProgramVars
{
    const std::byte* header;
    int* argc;
    char*** argv;
    char*** environment;
    char** program_name;
};
static_assert(sizeof(ProgramVars) == 40 && alignof(ProgramVars) == 8);

// Construct only within the exclusive launch scope; outlive the guest's exit callbacks.
class GuestProcessVars
{
  private:
    std::vector<std::string> argument_strings_;
    std::string executable_parameter_;

  public:
    GuestProcessVars(const std::byte* header, const std::filesystem::path& executable,
                     std::span<char*> arguments);
    ~GuestProcessVars();
    GuestProcessVars(const GuestProcessVars&) = delete;
    GuestProcessVars& operator=(const GuestProcessVars&) = delete;

    // The original startup vectors are independent of reassignment of the CRT globals.
    std::vector<char*> argv;
    std::array<char*, 1> envp{};
    std::array<char*, 2> apple;
    const ProgramVars variables;
};

void append_process_vars_symbols(std::vector<macho::HostSymbol>& system);
} // namespace logic_compat::runtime
