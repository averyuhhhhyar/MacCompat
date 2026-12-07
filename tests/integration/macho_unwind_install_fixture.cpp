// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/platform/elf_exports.hpp>
#include <logic_compat/runtime/launch.hpp>
#include <logic_compat/types.hpp>

#include <cstdio>
#include <cstdlib>
#include <string_view>

#include <unwind.h>

namespace
{
using Install = void (*)(_Unwind_Context*, _Unwind_Exception*, uptr, uptr);
thread_local Install guest_install;
thread_local uptr guest_frame;
} // namespace

// The translated FDE and the ObjC import both refer to this host personality.
// Interpose only in this runner, including when MacCompat is built as shared libraries.
extern "C" _Unwind_Reason_Code fixture_personality(int, _Unwind_Action, _Unwind_Exception_Class,
                                                   _Unwind_Exception*,
                                                   _Unwind_Context*) asm("__gxx_personality_v0");

extern "C" _Unwind_Reason_Code fixture_personality(int version, _Unwind_Action actions,
                                                   _Unwind_Exception_Class exception_class,
                                                   _Unwind_Exception* header,
                                                   _Unwind_Context* frame)
{
    static const logic_compat::platform::NativeLibrary cxx("libstdc++.so.6");
    static const auto real =
        reinterpret_cast<decltype(&fixture_personality)>(cxx.own_export("__gxx_personality_v0"));
    if (!real)
    {
        std::abort();
    }
    const bool handler = guest_install && actions == (_UA_CLEANUP_PHASE | _UA_HANDLER_FRAME) &&
                         _Unwind_GetRegionStart(frame) == guest_frame;
    const auto return_ip = handler ? _Unwind_GetIP(frame) : 0;
    const auto result = real(version, actions, exception_class, header, frame);
    if (handler && result == _URC_INSTALL_CONTEXT)
    {
        const int exception_reg = __builtin_eh_return_data_regno(0);
        const int selector_reg = __builtin_eh_return_data_regno(1);
        const auto pad = _Unwind_GetIP(frame);
        const auto selector = _Unwind_GetGR(frame, selector_reg);
        if (pad == return_ip || selector != 1 ||
            _Unwind_GetGR(frame, exception_reg) != reinterpret_cast<uptr>(header))
        {
            return _URC_FATAL_PHASE2_ERROR;
        }
        // Undo the native writes: only the guest's imports can now install the selected pad.
        _Unwind_SetGR(frame, exception_reg, 0);
        _Unwind_SetGR(frame, selector_reg, 0);
        _Unwind_SetIP(frame, return_ip);
        guest_install(frame, header, selector, pad);
    }
    return result;
}

int main(int argc, char** argv)
{
    using namespace logic_compat;
    if (argc != 2 && argc != 3)
    {
        return 1;
    }
    const std::filesystem::path guest = argv[1];
    const auto graph =
        macho::bind_graph(guest, guest.parent_path(),
                          macho::AbsoluteInstallNames::under_provider_root, runtime::host_images());
    if (!graph)
    {
        std::fprintf(stderr, "%s\n", graph.error().message.c_str());
        return 1;
    }
    const auto guest_code = [&](std::string_view name) -> uptr
    {
        const auto address = graph->find_export(name);
        if (!address || !*address)
        {
            return 0;
        }
        const auto sections = graph->find_unwind_sections(*address);
        return sections && *sections && (*sections)->image_index == 0 ? *address : 0;
    };
    guest_frame = guest_code("_raise_to_landing_pad");
    const auto install = guest_code("_install_context");
    if (!guest_frame || !install)
    {
        std::fprintf(stderr, "missing executable guest frame or install callback\n");
        return 1;
    }
    guest_install = reinterpret_cast<Install>(install);
    auto result = runtime::run_main(*graph, argc - 1, argv + 1);
    guest_install = nullptr;
    if (!result)
    {
        std::fprintf(stderr, "%s\n", result.error().message.c_str());
        return 1;
    }
    return *result;
}
