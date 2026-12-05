// SPDX-License-Identifier: GPL-3.0-or-later
#include "host_images_internal.hpp"

#include "../objc/gnu/runtime_api.hpp"

#include <array>
#include <cstdint>

namespace logic_compat::runtime
{
namespace
{

constexpr std::int32_t authorization_invalid_ref = -60002;
constexpr std::int32_t authorization_internal = -60008;
constexpr std::int32_t security_unimplemented = -4;

using objc::gnu::message;

::id allocate(const char* class_name)
{
    return message<::id>(objc::gnu::as_object(objc::gnu::lookup_class(class_name)), "alloc");
}

::id make_string(const char* text)
{
    return message<::id>(allocate("NSString"), "initWithUTF8String:", text);
}

template <typename Pointer> void clear_output(Pointer* output) noexcept
{
    if (output)
    {
        *output = nullptr;
    }
}

// There is no authorization service, and no valid authorization references.
std::int32_t authorize(const void*, const void*, std::uint32_t, const void** result) noexcept
{
    clear_output(result);
    return authorization_internal;
}

std::int32_t copy_rights(const void*, const void*, const void*, std::uint32_t,
                         void** rights) noexcept
{
    clear_output(rights);
    return authorization_invalid_ref;
}

std::int32_t free_authorization(const void*, std::uint32_t) noexcept
{
    return authorization_invalid_ref;
}

std::int32_t right_get(const char*, const void** definition) noexcept
{
    clear_output(definition);
    return authorization_internal;
}

std::int32_t right_set(const void*, const char*, const void*, const void*, const void*,
                       const void*) noexcept
{
    return authorization_invalid_ref;
}

// An unavailable verifier is distinct from a successful check or unsigned code.
std::int32_t unavailable_code_object(const void*, std::uint32_t, const void** result) noexcept
{
    clear_output(result);
    return security_unimplemented;
}

std::int32_t import_items(const void*, const void*, std::uint32_t*, std::uint32_t*, std::uint32_t,
                          const void*, const void*, const void** items) noexcept
{
    clear_output(items);
    return security_unimplemented;
}

const void* unavailable_transform(const void** error)
{
    if (error)
    {
        // Security callers release CFError results through the CF adapter.
        static const ::id domain = make_string("NSOSStatusErrorDomain");
        *error = message<::id>(allocate("NSError"), "initWithDomain:code:userInfo:", domain,
                               static_cast<long>(security_unimplemented), ::id{});
    }
    return nullptr;
}

const void* digest_transform(const void*, long, const void** error)
{
    return unavailable_transform(error);
}

const void* verify_transform(const void*, const void*, const void** error)
{
    return unavailable_transform(error);
}

const void* group_transform() noexcept
{
    return nullptr;
}

const void* read_transform(const void*) noexcept
{
    return nullptr;
}

const void* connect_transforms(const void*, const void*, const void*, const void*, const void*,
                               const void** error)
{
    return unavailable_transform(error);
}

const void* execute_transform(const void*, const void** error)
{
    return unavailable_transform(error);
}

} // namespace

macho::HostImage security_image()
{
    static const ::id sha1 = make_string("SHA1 Digest");
    static const ::id input = make_string("INPUT");
    static const ::id output = make_string("OUTPUT");
    static const std::array exports{
        function("_AuthorizationCreate", &authorize),
        function("_AuthorizationCopyRights", &copy_rights),
        function("_AuthorizationFree", &free_authorization),
        function("_AuthorizationRightGet", &right_get),
        function("_AuthorizationRightSet", &right_set),
        function("_SecStaticCodeCreateWithPath", &unavailable_code_object),
        function("_SecCodeCopyDesignatedRequirement", &unavailable_code_object),
        function("_SecItemImport", &import_items),
        function("_SecDigestTransformCreate", &digest_transform),
        function("_SecVerifyTransformCreate", &verify_transform),
        function("_SecTransformCreateGroupTransform", &group_transform),
        function("_SecTransformCreateReadTransformWithReadStream", &read_transform),
        function("_SecTransformConnectTransforms", &connect_transforms),
        function("_SecTransformExecute", &execute_transform),
        macho::HostSymbol{"_kSecDigestSHA1", reinterpret_cast<std::uintptr_t>(&sha1), sizeof(sha1)},
        macho::HostSymbol{"_kSecTransformInputAttributeName",
                          reinterpret_cast<std::uintptr_t>(&input), sizeof(input)},
        macho::HostSymbol{"_kSecTransformOutputAttributeName",
                          reinterpret_cast<std::uintptr_t>(&output), sizeof(output)},
    };
    return {"/System/Library/Frameworks/Security.framework/Versions/A/Security", exports};
}

} // namespace logic_compat::runtime
