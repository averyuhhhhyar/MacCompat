// SPDX-License-Identifier: GPL-3.0-or-later
#include "process_vars.hpp"
#include "timezone.hpp"

#include <cstring>
#include <string_view>

namespace logic_compat::runtime
{
namespace
{
// Host-image data bind addresses must exist before a graph is even bound. Each launch owns
// their contents from before its first initializer until after its last process callback.
struct CrtGlobals
{
    int argc;
    char** argv;
    char** environment;
    char* program_name;
    const std::byte* header;
};
constinit CrtGlobals globals{};

int* guest_argc() noexcept
{
    return &globals.argc;
}

char*** guest_argv() noexcept
{
    return &globals.argv;
}

char*** guest_environment() noexcept
{
    return &globals.environment;
}

char** guest_program_name() noexcept
{
    return &globals.program_name;
}

const std::byte* guest_executable_header() noexcept
{
    return globals.header;
}

} // namespace

char* guest_getenv(const char* name) noexcept
{
    if (!name || !globals.environment)
    {
        return nullptr;
    }
    // Darwin's libc ends the lookup key at the first '=' even if the caller supplied a value.
    const auto length = std::strcspn(name, "=");
    for (auto slot = globals.environment; *slot; ++slot)
    {
        if (std::strncmp(*slot, name, length) == 0 && (*slot)[length] == '=')
        {
            return *slot + length + 1;
        }
    }
    return nullptr;
}

GuestProcessVars::GuestProcessVars(const std::byte* header, const std::filesystem::path& executable,
                                   std::span<char*> arguments)
    : argument_strings_(arguments.begin(), arguments.end()),
      executable_parameter_("executable_path=" + executable.native()),
      // argc argument pointers, three vector terminators, and one Apple parameter.
      startup_pointers_(arguments.size() + 4), argv(startup_pointers_.data()),
      envp(argv + arguments.size() + 1), apple(envp + 1),
      variables{header, &globals.argc, &globals.argv, &globals.environment, &globals.program_name}
{
    for (usize i = 0; i < arguments.size(); ++i)
    {
        argv[i] = argument_strings_[i].data();
    }
    apple[0] = executable_parameter_.data();
    // dyld derives progname from the executable_path Apple parameter, regardless of argv[0].
    char* const path = executable_parameter_.data() + std::string_view("executable_path=").size();
    char* const slash = std::strrchr(path, '/');
    begin_timezone();
    globals = {static_cast<int>(arguments.size()), argv, envp, slash ? slash + 1 : path, header};
}

GuestProcessVars::~GuestProcessVars()
{
    end_timezone();
    globals = {};
}

void append_process_vars_symbols(std::vector<macho::HostSymbol>& system)
{
    system.insert(
        system.end(),
        {macho::host_function("__NSGetArgc", &guest_argc),
         macho::host_function("__NSGetArgv", &guest_argv),
         macho::host_function("__NSGetEnviron", &guest_environment),
         macho::host_function("__NSGetProgname", &guest_program_name),
         macho::host_function("__NSGetMachExecuteHeader", &guest_executable_header),
         {"_environ", reinterpret_cast<uptr>(&globals.environment), sizeof(globals.environment)},
         {"___progname", reinterpret_cast<uptr>(&globals.program_name),
          sizeof(globals.program_name)},
         macho::host_function("_getenv", &guest_getenv)});
    append_timezone_symbols(system);
}
} // namespace logic_compat::runtime
