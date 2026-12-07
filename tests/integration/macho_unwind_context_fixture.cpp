// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>
#include <logic_compat/types.hpp>

#include <array>
#include <cstdio>
#include <vector>

#include <unwind.h>

namespace
{
using CheckFrame = int (*)(_Unwind_Context*, uptr);

struct Caller
{
    uptr return_address;
    CheckFrame check;
    int result;
};

extern "C" int capture_caller(CheckFrame check)
{
    Caller caller{reinterpret_cast<uptr>(__builtin_return_address(0)), check, 1};
    _Unwind_Backtrace(
        [](_Unwind_Context* frame, void* argument)
        {
            auto& caller = *static_cast<Caller*>(argument);
            if (_Unwind_GetIP(frame) != caller.return_address)
            {
                return _URC_NO_REASON;
            }
            caller.result = caller.check(frame, caller.return_address);
            return _URC_END_OF_STACK;
        },
        &caller);
    return caller.result;
}
} // namespace

int main(int argc, char** argv)
{
    using namespace logic_compat;
    if (argc != 2)
    {
        return 1;
    }
    const std::filesystem::path guest = argv[1];
    const auto system = runtime::host_images();
    std::vector<macho::HostImage> hosts(system.begin(), system.end());
    const std::array symbols{macho::host_function("_capture_caller", capture_caller)};
    hosts.push_back({"/usr/lib/libFrameTest.dylib", symbols});
    auto graph = macho::bind_graph(guest, guest.parent_path(),
                                   macho::AbsoluteInstallNames::under_provider_root, hosts);
    if (!graph)
    {
        std::fprintf(stderr, "%s\n", graph.error().message.c_str());
        return 1;
    }
    auto result = runtime::run_main(*graph, 1, argv + 1);
    if (!result)
    {
        std::fprintf(stderr, "%s\n", result.error().message.c_str());
        return 1;
    }
    return *result;
}
