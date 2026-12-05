// SPDX-License-Identifier: GPL-3.0-or-later
#include "host_images_internal.hpp"

#include <logic_compat/logging.hpp>
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/runtime/bundle.hpp>
#include <logic_compat/runtime/launch.hpp>

#include <array>
#include <cstdio>
#include <cstdlib>

namespace logic_compat::runtime
{
namespace
{

using objc::darwin::ClassPair;

std::filesystem::path main_executable;

// Lazy stubs name this entry. Every lazy pointer is bound before guest code
// runs, so reaching it means a stub was not bound.
[[noreturn]] void dyld_stub_binder()
{
    std::fputs("dyld_stub_binder reached: a lazy pointer was not bound at load\n", stderr);
    std::abort();
}

int application_main(int, const char**)
{
    const auto principal = bundle_principal_class(main_executable);
    if (!principal)
    {
        log_error("NSApplicationMain: bundle metadata: {}", principal.error());
        return EXIT_FAILURE;
    }
    log_error("NSApplicationMain: host-provided AppKit has no application run loop yet");
    return EXIT_FAILURE;
}

// A class with NSObject's behavior only: guest references bind and any other
// message stops with an unrecognized-selector diagnostic naming it.
struct DeclaredClass
{
    DeclaredClass(const char* name, std::string_view class_symbol, std::string_view meta_symbol)
        : class_symbol(class_symbol), meta_symbol(meta_symbol)
    {
        objc::darwin::define_class(pair, name, objc::darwin::nsobject_class(), 0, {}, {});
    }

    void append_to(std::vector<macho::HostSymbol>& symbols) const
    {
        symbols.push_back(
            {class_symbol, reinterpret_cast<std::uintptr_t>(&pair.cls), sizeof(pair.cls)});
        symbols.push_back(
            {meta_symbol, reinterpret_cast<std::uintptr_t>(&pair.meta), sizeof(pair.meta)});
    }

    ClassPair pair;
    std::string_view class_symbol;
    std::string_view meta_symbol;
};

#define LOGIC_DECLARED_CLASS(name)                                                                 \
    DeclaredClass                                                                                  \
    {                                                                                              \
        #name, "_OBJC_CLASS_$_" #name, "_OBJC_METACLASS_$_" #name                                  \
    }

template <typename Function> macho::HostSymbol function(std::string_view name, Function* target)
{
    return {name, reinterpret_cast<std::uintptr_t>(target), 0};
}

struct Tables
{
    Tables()
    {
        for (const auto& declared : foundation_classes)
        {
            declared.append_to(foundation);
        }
        for (const auto& declared : appkit_classes)
        {
            declared.append_to(appkit);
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

    std::array<DeclaredClass, 2> foundation_classes{LOGIC_DECLARED_CLASS(NSBundle),
                                                    LOGIC_DECLARED_CLASS(NSString)};
    std::array<DeclaredClass, 2> appkit_classes{LOGIC_DECLARED_CLASS(NSApplication),
                                                LOGIC_DECLARED_CLASS(NSWorkspace)};
    std::vector<macho::HostSymbol> system;
    std::vector<macho::HostSymbol> foundation;
    std::vector<macho::HostSymbol> appkit;
    std::array<macho::HostImage, 4> images;
};

} // namespace

void set_main_executable(const std::filesystem::path& path)
{
    main_executable = path;
}

void prepare_guest_process(int, char**)
{
}

std::span<const macho::HostImage> host_images()
{
    // Class identities are exported by address and must outlive guest code.
    static const auto* const tables = new Tables;
    return tables->images;
}

} // namespace logic_compat::runtime
