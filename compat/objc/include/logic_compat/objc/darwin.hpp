// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/binding.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

// The Objective-C runtime as guest images see it. Classes compiled for Darwin
// are registered with the host runtime (libobjc2), which creates its own class
// objects for them; the handles here are opaque outside the adapter.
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

// The fixed prefix of a compiled class record, as read while validating an
// image.
struct ClassObject
{
    Class isa;
    Class superclass;
    void* cache[2];
    std::uintptr_t data;
};

[[nodiscard]] Sel sel_register(std::string_view name);

[[nodiscard]] Class nsobject_class();
[[nodiscard]] Class lookup_class(std::string_view name);
// True for a registered class or metaclass.
[[nodiscard]] bool is_class(const void* pointer);
[[nodiscard]] const char* class_name(Class cls);

// These dispatch -retain, -release and -autorelease. Nil is accepted.
Id retain(Id object);
void release(Id object);
Id autorelease(Id object);
// Pools are per thread. Popping a token drains it and every younger pool.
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

// Symbols of /usr/lib/libobjc.A.dylib implemented here, for macho::HostImage.
[[nodiscard]] auto libobjc_symbols() -> std::span<const macho::HostSymbol>;
[[nodiscard]] macho::HostSymbol ns_exception_type_symbol();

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
