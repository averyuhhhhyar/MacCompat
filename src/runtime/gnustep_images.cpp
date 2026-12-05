// SPDX-License-Identifier: GPL-3.0-or-later
// Host images when Foundation is GNUstep base on the GNU runtime.
#include "host_images_internal.hpp"

#include "../appkit/gnustep_appkit.hpp"
#include "../objc/gnu/runtime_api.hpp"

#include <logic_compat/logging.hpp>
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/runtime/bundle.hpp>
#include <logic_compat/runtime/launch.hpp>

#include <cstdio>
#include <cstdlib>
#include <deque>

namespace logic_compat::runtime
{
namespace
{

::id main_bundle;

using objc::gnu::implementation;
using objc::gnu::message;

::id class_object(const char* name)
{
    return reinterpret_cast<::id>(objc::gnu::lookup_class(name));
}

[[noreturn]] void dyld_stub_binder()
{
    std::fputs("dyld_stub_binder reached: a lazy pointer was not bound at load\n", stderr);
    std::abort();
}

::id guest_main_bundle(::id, ::SEL)
{
    return main_bundle;
}

// Called only from a landing pad, which only an unwinder can enter.
[[noreturn]] void unwind_resume(void*)
{
    std::fputs("_Unwind_Resume reached: unwinding through Mach-O code is not implemented\n",
               stderr);
    std::abort();
}

template <typename Function> macho::HostSymbol function(std::string_view name, Function* target)
{
    return {name, reinterpret_cast<std::uintptr_t>(target), 0};
}

// What clang emits for an @"…" literal: static storage whose isa is bound to
// ___CFConstantStringClassReference. GNUstep keeps its retain count in front
// of an object, where a literal has none, so ownership messages are inert.
namespace constant_string
{

struct Literal
{
    ::Class isa;
    std::uint64_t flags;
    const void* characters;
    unsigned long length;
};

constexpr std::uint64_t utf16_flag = 0x10;

unsigned long length(::id self, ::SEL)
{
    return reinterpret_cast<const Literal*>(self)->length;
}

unsigned short character_at_index(::id self, ::SEL, unsigned long index)
{
    const auto* const literal = reinterpret_cast<const Literal*>(self);
    if (index >= literal->length)
    {
        std::fprintf(stderr,
                     "-[__NSCFConstantString characterAtIndex:]: index %lu beyond length %lu\n",
                     index, literal->length);
        std::abort();
    }
    return (literal->flags & utf16_flag) != 0
               ? static_cast<const std::uint16_t*>(literal->characters)[index]
               : static_cast<const unsigned char*>(literal->characters)[index];
}

::id self_only(::id self, ::SEL)
{
    return self;
}

::id copy_with_zone(::id self, ::SEL, void*)
{
    return self;
}

void nothing(::id, ::SEL)
{
}

unsigned long unlimited(::id, ::SEL)
{
    return ~0UL;
}

::Class define()
{
    const auto cls =
        objc_allocateClassPair(objc::gnu::lookup_class("NSString"), "__NSCFConstantString", 0);
    const auto add = [&](const char* name, IMP method, const char* types)
    {
        class_addMethod(cls, sel_registerName(name), method, types);
    };
    add("length", implementation(&length), "Q16@0:8");
    add("characterAtIndex:", implementation(&character_at_index), "S24@0:8Q16");
    add("retain", implementation(&self_only), "@16@0:8");
    add("autorelease", implementation(&self_only), "@16@0:8");
    add("release", implementation(&nothing), "v16@0:8");
    add("dealloc", implementation(&nothing), "v16@0:8");
    add("retainCount", implementation(&unlimited), "Q16@0:8");
    add("copyWithZone:", implementation(&copy_with_zone), "@24@0:8^v16");
    objc_registerClassPair(cls);
    return cls;
}

} // namespace constant_string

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
        appkit::append_gnustep_appkit(appkit, names);
        system.push_back(function("dyld_stub_binder", &dyld_stub_binder));
        system.push_back(function("__Unwind_Resume", &unwind_resume));
        // libobjc2's block runtime and classes follow the Apple block ABI.
        system.push_back(function("__Block_copy", &::_Block_copy));
        system.push_back(function("__Block_release", &::_Block_release));
        system.push_back(function("__Block_object_assign", &::_Block_object_assign));
        system.push_back(function("__Block_object_dispose", &::_Block_object_dispose));
        for (const auto& [name, cls] :
             {std::pair{"__NSConcreteStackBlock", &::_NSConcreteStackBlock},
              std::pair{"__NSConcreteGlobalBlock", &::_NSConcreteGlobalBlock},
              std::pair{"__NSConcreteMallocBlock", &::_NSConcreteMallocBlock}})
        {
            system.push_back({name, reinterpret_cast<std::uintptr_t>(cls), sizeof(void*)});
        }
        core_foundation.push_back({"___CFConstantStringClassReference",
                                   reinterpret_cast<std::uintptr_t>(constant_string::define()),
                                   sizeof(void*)});
        images = {
            macho::HostImage{"/usr/lib/libobjc.A.dylib", objc::darwin::libobjc_symbols()},
            macho::HostImage{"/usr/lib/libSystem.B.dylib", system},
            macho::HostImage{
                "/System/Library/Frameworks/Foundation.framework/Versions/C/Foundation",
                foundation},
            macho::HostImage{"/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit",
                             appkit},
            macho::HostImage{
                "/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation",
                core_foundation},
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
    std::vector<macho::HostSymbol> core_foundation;
    std::array<macho::HostImage, 5> images;
};

} // namespace

// GNUstep derives its main bundle from the host process. The guest's is the
// .app containing its executable, or else the executable's directory.
void set_main_executable(const std::filesystem::path& path)
{
    appkit::set_application_executable(path);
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
