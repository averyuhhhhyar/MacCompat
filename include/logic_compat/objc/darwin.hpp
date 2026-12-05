// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// Objective-C runtime whose objects and classes use the 64-bit Darwin layout,
// so compiler-emitted class records are the class objects and guest code can
// read an isa or superclass directly. Selectors are interned C strings.
namespace logic_compat::objc::darwin
{

struct ClassObject;

struct Object
{
    ClassObject* isa;
};

using Id = Object*;
using Class = ClassObject*;
using Sel = const char*;
using Imp = void (*)();

// The fixed prefix of a compiled class record. The runtime owns `cache` once a
// class is registered and never changes `data`.
struct ClassObject
{
    Class isa;
    Class superclass;
    void* cache[2];
    std::uintptr_t data;
};

struct MethodSpec
{
    const char* selector;
    const char* types;
    Imp imp;
};

template <typename Function> [[nodiscard]] Imp imp(Function* function) noexcept
{
    return reinterpret_cast<Imp>(function);
}

// Storage for a host-defined class and its metaclass. Its address is the class
// identity exported to guests, so it must never move or be destroyed.
struct ClassPair
{
    ClassObject cls{};
    ClassObject meta{};
};

[[nodiscard]] Sel sel_register(std::string_view name);

// Registers a host class once. Instances get ivar_bytes of zeroed storage
// after the superclass's, at ivar_offset(). A null superclass defines a root.
// Aborts on a duplicate name, an unregistered superclass or reused storage.
Class define_class(ClassPair& storage, const char* name, Class superclass, std::size_t ivar_bytes,
                   std::span<const MethodSpec> instance_methods,
                   std::span<const MethodSpec> class_methods);
// Adds or replaces methods, as a category does.
void add_methods(Class cls, std::span<const MethodSpec> instance_methods,
                 std::span<const MethodSpec> class_methods);

[[nodiscard]] Class nsobject_class();
[[nodiscard]] Class lookup_class(std::string_view name);
// True for a registered class or metaclass.
[[nodiscard]] bool is_class(const void* pointer);
[[nodiscard]] const char* class_name(Class cls);
[[nodiscard]] std::size_t instance_size(Class cls);
// Offset of the first ivar a subclass of `superclass` may place.
[[nodiscard]] std::size_t ivar_offset(Class superclass);
[[nodiscard]] bool is_kind_of(Class cls, Class ancestor);
// The implementation a send would reach, or null. Does not run +initialize.
[[nodiscard]] Imp method_implementation(Class cls, Sel selector);

// Zeroed storage with the isa set and one owner. Runs .cxx_construct.
[[nodiscard]] Id create_instance(Class cls, std::size_t extra_bytes = 0);

// These dispatch -retain, -release and -autorelease. Nil is accepted.
Id retain(Id object);
void release(Id object);
Id autorelease(Id object);
// Pools are per thread. Popping a token drains it and every younger pool. An
// autorelease outside any pool is drained when its thread exits.
[[nodiscard]] void* pool_push();
void pool_pop(void* token);

extern "C"
{
    // Guest entry points with the Darwin x86_64 messenger contracts.
    void logic_compat_objc_msgSend();
    void logic_compat_objc_msgSend_stret();
    void logic_compat_objc_msgSend_fpret();
    void logic_compat_objc_msgSend_fp2ret();
    void logic_compat_objc_msgSendSuper();
    void logic_compat_objc_msgSendSuper_stret();
    void logic_compat_objc_msgSendSuper2();
    void logic_compat_objc_msgSendSuper2_stret();
}

// Calls through the messenger with the given C signature. An unimplemented
// selector logs the receiver's class and the selector, then aborts.
template <typename Result, typename... Arguments>
Result send(Id receiver, Sel selector, Arguments... arguments)
{
    using Function = Result (*)(Id, Sel, Arguments...);
    return reinterpret_cast<Function>(&logic_compat_objc_msgSend)(receiver, selector, arguments...);
}

// Symbols of /usr/lib/libobjc.A.dylib implemented here, for macho::HostImage.
[[nodiscard]] std::span<const macho::HostSymbol> libobjc_symbols();

// Registers the selectors, protocols, classes and categories of one mapped
// file image, then sends +load. Every metadata pointer is checked against the
// image's segments before anything is published; on error nothing has changed.
// Superclasses outside the image must already be registered. Swift classes
// are rejected. Images are never unregistered.
struct RegisteredImage
{
    std::size_t classes;
    std::size_t categories;
    std::size_t protocols;
};
[[nodiscard]] std::expected<RegisteredImage, macho::ParseError>
register_image(const macho::BoundGraph& bound, std::size_t image_index);

} // namespace logic_compat::objc::darwin
