// SPDX-License-Identifier: GPL-3.0-or-later
// Host images when Foundation is GNUstep base on the GNU runtime.
#include "host_images_internal.hpp"

#include <logic_compat/logging.hpp>
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/runtime/bundle.hpp>
#include <logic_compat/runtime/launch.hpp>

#include <objc/message.h>
#include <objc/runtime.h>

#include <cstdio>
#include <cstdlib>
#include <deque>

namespace logic_compat::runtime
{
namespace
{

std::filesystem::path main_executable;
::id main_bundle;

template <typename Result, typename... Arguments>
Result message(::id receiver, const char* name, Arguments... arguments)
{
    const ::SEL selector = sel_registerName(name);
    const auto implementation = reinterpret_cast<void (*)()>(objc_msg_lookup(receiver, selector));
    return reinterpret_cast<Result (*)(::id, ::SEL, Arguments...)>(implementation)(
        receiver, selector, arguments...);
}

::id class_object(const char* name)
{
    return reinterpret_cast<::id>(objc_lookUpClass(name));
}

[[noreturn]] void dyld_stub_binder()
{
    std::fputs("dyld_stub_binder reached: a lazy pointer was not bound at load\n", stderr);
    std::abort();
}

int application_main(int, const char**)
{
    const auto info = bundle_info(main_executable);
    if (!info)
    {
        log_error("NSApplicationMain: bundle metadata: {}", info.error());
        return EXIT_FAILURE;
    }
    if (*info && (*info)->main_nib)
    {
        log_error("NSApplicationMain: cannot load main nib {}: nib loading is not implemented",
                  *(*info)->main_nib);
        return EXIT_FAILURE;
    }
    log_error("NSApplicationMain: no AppKit run loop is implemented");
    return EXIT_FAILURE;
}

::id guest_main_bundle(::id, ::SEL)
{
    return main_bundle;
}

template <typename Function> macho::HostSymbol function(std::string_view name, Function* target)
{
    return {name, reinterpret_cast<std::uintptr_t>(target), 0};
}

struct Tables
{
    Tables()
    {
        // Every class the runtime knows now belongs to GNUstep base or libobjc.
        std::vector<::Class> classes(static_cast<std::size_t>(objc_getClassList(nullptr, 0)));
        objc_getClassList(classes.data(), static_cast<int>(classes.size()));
        for (const auto cls : classes)
        {
            append_class(foundation, cls);
        }
        // Declared only: guest references bind and messages beyond NSObject's
        // raise GNUstep's unrecognized-selector exception.
        for (const char* name : {"NSApplication", "NSWorkspace"})
        {
            const auto cls = objc_allocateClassPair(objc_lookUpClass("NSObject"), name, 0);
            objc_registerClassPair(cls);
            append_class(appkit, cls);
        }
        appkit.push_back(function("_NSApplicationMain", &application_main));
        system.push_back(function("dyld_stub_binder", &dyld_stub_binder));
        images = {
            macho::HostImage{"/usr/lib/libobjc.A.dylib", objc::darwin::libobjc_symbols()},
            macho::HostImage{"/usr/lib/libSystem.B.dylib", system},
            macho::HostImage{
                "/System/Library/Frameworks/Foundation.framework/Versions/C/Foundation",
                foundation},
            macho::HostImage{"/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit",
                             appkit},
        };
    }

    void append_class(std::vector<macho::HostSymbol>& symbols, ::Class cls)
    {
        const std::string name = class_getName(cls);
        const auto address = [](const void* object)
        {
            return reinterpret_cast<std::uintptr_t>(object);
        };
        symbols.push_back(
            {names.emplace_back("_OBJC_CLASS_$_" + name), address(cls), sizeof(void*)});
        symbols.push_back({names.emplace_back("_OBJC_METACLASS_$_" + name),
                           address(object_getClass(reinterpret_cast<::id>(cls))), sizeof(void*)});
    }

    std::deque<std::string> names;
    std::vector<macho::HostSymbol> system;
    std::vector<macho::HostSymbol> foundation;
    std::vector<macho::HostSymbol> appkit;
    std::array<macho::HostImage, 4> images;
};

} // namespace

// GNUstep derives its main bundle from the host process. The guest's is the
// .app containing its executable, or else the executable's directory.
void set_main_executable(const std::filesystem::path& path)
{
    main_executable = path;
    const auto info = bundle_info(path);
    const auto directory = info && *info ? (*info)->bundle_path : path.parent_path();
    const ::id text =
        message<::id>(class_object("NSString"), "stringWithUTF8String:", directory.c_str());
    main_bundle =
        message<::id>(message<::id>(class_object("NSBundle"), "alloc"), "initWithPath:", text);
    class_replaceMethod(object_getClass(class_object("NSBundle")), sel_registerName("mainBundle"),
                        reinterpret_cast<IMP>(reinterpret_cast<void (*)()>(&guest_main_bundle)),
                        "@16@0:8");
}

std::span<const macho::HostImage> host_images()
{
    static const auto* const tables = new Tables;
    return tables->images;
}

} // namespace logic_compat::runtime
