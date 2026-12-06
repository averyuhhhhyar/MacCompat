// SPDX-License-Identifier: GPL-3.0-or-later
// Process lookup adapted from Darling's HIServices/src/Processes.cpp.
/*
This file is part of Darling.

Copyright (C) 2012-2013 Lubos Dolezel

Darling is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Darling is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Darling.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <logic_compat/application_services/image.hpp>
#include <logic_compat/darwin/process.hpp>
#include <logic_compat/objc/gnu/foundation_objects.hpp>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

#include <signal.h>
#include <unistd.h>

namespace logic_compat::application_services
{
namespace
{

using objc::gnu::retained_string;

struct ProcessSerialNumber
{
    std::uint32_t high;
    std::uint32_t low;
};
static_assert(sizeof(ProcessSerialNumber) == 8);

constexpr std::uint32_t current_process = 2;
constexpr std::int32_t param_error = -50;
constexpr std::int32_t process_not_found = -600;

std::string guest_process_display_name;

bool process_exists(std::int32_t pid) noexcept
{
    return pid > 0 && (::kill(pid, 0) == 0 || errno == EPERM);
}

std::int32_t get_process_for_pid(std::int32_t pid, ProcessSerialNumber* serial) noexcept
{
    if (!serial)
    {
        return param_error;
    }
    // A host PID of 2 must not alias the guest's reserved current-process PSN.
    if ((pid == static_cast<std::int32_t>(current_process) &&
         pid != logic_compat_darwin_getpid()) ||
        !process_exists(pid))
    {
        return process_not_found;
    }
    *serial = {0, static_cast<std::uint32_t>(pid)};
    return 0;
}

::id copy_native_executable_name(std::int32_t pid)
{
    char proc_path[32];
    std::snprintf(proc_path, sizeof(proc_path), "/proc/%d/exe", pid);
    std::array<char, 4096> executable;
    const auto length = ::readlink(proc_path, executable.data(), executable.size());
    if (length <= 0 || static_cast<std::size_t>(length) == executable.size())
    {
        return nullptr;
    }
    executable[static_cast<std::size_t>(length)] = '\0';
    const auto* slash = std::strrchr(executable.data(), '/');
    const auto* name = slash ? slash + 1 : executable.data();
    return *name ? retained_string(name) : nullptr;
}

std::int32_t copy_process_name(const ProcessSerialNumber* serial, const void** name)
{
    if (!name)
    {
        return param_error;
    }
    *name = nullptr;
    if (!serial)
    {
        return param_error;
    }
    if (serial->high != 0 || serial->low == 0 ||
        serial->low > std::numeric_limits<std::int32_t>::max())
    {
        return process_not_found;
    }

    const auto self = logic_compat_darwin_getpid();
    const auto pid = serial->low == current_process ? self : static_cast<std::int32_t>(serial->low);
    if (pid == self)
    {
        if (!guest_process_display_name.empty())
        {
            *name = retained_string(guest_process_display_name.c_str());
        }
    }
    else
    {
        *name = copy_native_executable_name(pid);
    }
    return *name ? 0 : process_not_found;
}

} // namespace

void set_guest_process_display_name(std::string name)
{
    guest_process_display_name = std::move(name);
}

auto image() -> macho::HostImage
{
    static const std::array exports{macho::host_function("_GetProcessForPID", &get_process_for_pid),
                                    macho::host_function("_CopyProcessName", &copy_process_name)};
    return {
        "/System/Library/Frameworks/ApplicationServices.framework/Versions/A/ApplicationServices",
        exports};
}

} // namespace logic_compat::application_services
