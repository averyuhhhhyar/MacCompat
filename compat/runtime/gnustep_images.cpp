// SPDX-License-Identifier: GPL-3.0-or-later
// Host images when Foundation is GNUstep base on the GNU runtime.
#include "exit_handlers.hpp"
#include "guest_mappings.hpp"
#include "host_images_internal.hpp"
#include "image_queries.hpp"
#include "process_vars.hpp"
#include "pthread_keys.hpp"
#include "unfair_lock.hpp"

#include <logic_compat/apple_archive/image.hpp>
#include <logic_compat/application_services/image.hpp>
#include <logic_compat/coredata/descriptors.h>
#include <logic_compat/corefoundation/cf_bundle.h>
#include <logic_compat/corefoundation/cf_preferences.h>
#include <logic_compat/corefoundation/cf_string_encoding.hpp>
#include <logic_compat/darwin/assert.hpp>
#include <logic_compat/darwin/file_status.hpp>
#include <logic_compat/darwin/integer_conversion.hpp>
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/math.hpp>
#include <logic_compat/darwin/numeric_locale.hpp>
#include <logic_compat/darwin/memory.hpp>
#include <logic_compat/darwin/process.hpp>
#include <logic_compat/darwin/pthread.hpp>
#include <logic_compat/darwin/rune_locale.hpp>
#include <logic_compat/dispatch/dispatch_bridge.h>
#include <logic_compat/gameplaykit/rtree.h>
#include <logic_compat/item_provider/data.h>
#include <logic_compat/itunes_library/library.h>
#include <logic_compat/libutil/expand_number.hpp>
#include <logic_compat/logging.hpp>
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/os_log/exports.hpp>
#include <logic_compat/platform/elf_exports.hpp>
#include <logic_compat/runtime/bundle.hpp>
#include <logic_compat/runtime/launch.hpp>
#include <logic_compat/security/image.hpp>
#include <logic_compat/service_management/image.hpp>
#include <logic_compat/swiftui/unit_point.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>
#include <optional>

#include <sys/random.h>
#include <unistd.h>
#include <unwind.h>

#ifdef LOGIC_HAVE_BZIP2
#include "bzip2_image.hpp"
#endif

#ifdef LOGIC_GNUSTEP_GUI
#include <logic_compat/appkit/gnustep_appkit.hpp>
#include <logic_compat/appkit/guest_exports.hpp>
#endif

namespace logic_compat::runtime
{
namespace
{

::id main_bundle;

// Darwin's LP64 NSRect stores x, y, width, and height as consecutive doubles.
constexpr std::array<f64, 4> ns_zero_rect{};
static_assert(sizeof(ns_zero_rect) == 32 && alignof(decltype(ns_zero_rect)) == 8);

// The Intel foreign-exception header and cleanup reason match the host unwinder.
static_assert(sizeof(_Unwind_Exception) == 32 && alignof(_Unwind_Exception) == 16 &&
              offsetof(_Unwind_Exception, exception_cleanup) == 8 &&
              _URC_FOREIGN_EXCEPTION_CAUGHT == 1);

using objc::gnu::implementation;
using objc::gnu::message;

::id class_object(const char* name)
{
    return reinterpret_cast<::id>(objc::gnu::lookup_class(name));
}

::id retained_string(const char* text)
{
    return message<::id>(message<::id>(class_object("NSString"), "alloc"),
                         "initWithUTF8String:", text);
}

unsigned char cf_boolean_value(::id value)
{
    return message<BOOL>(value, "boolValue") != 0;
}

std::uint32_t cf_encoding_from_iana_name(::id name)
{
    if (!name || !message<BOOL>(name, "isKindOfClass:", class_object("NSString")))
    {
        return cf_string_encoding_invalid;
    }
    const char* const text = message<const char*>(name, "UTF8String");
    return text ? cf_string_encoding_from_iana_name(text) : cf_string_encoding_invalid;
}

[[noreturn]] void dyld_stub_binder()
{
    std::fputs("dyld_stub_binder reached: a lazy pointer was not bound at load\n", stderr);
    std::abort();
}

std::array<std::uint64_t, 8> make_stack_chk_guard() noexcept
{
    std::array<std::uint64_t, 8> guard;
    do
    {
        if (::getentropy(guard.data(), sizeof(guard)) != 0)
        {
            std::perror("cannot initialize guest stack protector");
            std::abort();
        }
    } while (guard.front() == 0);
    return guard;
}

[[noreturn]] void stack_chk_fail() noexcept
{
    constexpr char message[] = "logic-compat: guest stack protector failure\n";
    [[maybe_unused]] const auto written = ::write(STDERR_FILENO, message, sizeof(message) - 1);
    std::abort();
}

::id guest_main_bundle(::id, ::SEL)
{
    return main_bundle;
}

void* darwin_aligned_alloc(std::size_t alignment, std::size_t size) noexcept
{
    constexpr int darwin_enomem = 12;
    constexpr int darwin_einval = 22;
    // Intel libmalloc reserves two 4 KiB pages before checking C11 alignment.
    constexpr auto max_size = std::numeric_limits<std::size_t>::max() - 2 * 4096;
    if (size > max_size)
    {
        *logic_compat_darwin_error() = darwin_enomem;
        return nullptr;
    }
    if (alignment < sizeof(void*) || !std::has_single_bit(alignment) || size % alignment != 0)
    {
        *logic_compat_darwin_error() = darwin_einval;
        return nullptr;
    }
    void* block = nullptr;
    if (::posix_memalign(&block, alignment, size != 0 ? size : 1) != 0)
    {
        *logic_compat_darwin_error() = darwin_enomem;
    }
    return block;
}

void* darwin_bzero(void* destination, std::size_t length) noexcept
{
    // Intel Darwin leaves the destination in RAX despite the void declaration.
    return length == 0 ? destination : std::memset(destination, 0, length);
}

void darwin_memset_pattern16(void* destination, const void* pattern, std::size_t length) noexcept
{
    auto* out = static_cast<std::byte*>(destination);
    std::array<std::byte, 16> block;
    if (length >= block.size())
    {
        std::memcpy(block.data(), pattern, block.size());
        do
        {
            std::memcpy(out, block.data(), block.size());
            out += block.size();
            length -= block.size();
        } while (length >= block.size());
        pattern = block.data();
    }
    if (length != 0)
    {
        std::memmove(out, pattern, length);
    }
}

// C library functions with the same types, calling convention and contract
// on Darwin and Linux x86_64. Anything that differs gets its own adapter.
void append_shared_c_library(std::vector<macho::HostSymbol>& system)
{
    using Size = std::size_t;
    static_assert(sizeof(wchar_t) == 4 && alignof(wchar_t) == 4 &&
                  std::numeric_limits<wchar_t>::is_signed);
    system.insert(
        system.end(),
        {function("_memcpy", static_cast<void* (*)(void*, const void*, Size)>(&std::memcpy)),
         function("_memmove", static_cast<void* (*)(void*, const void*, Size)>(&std::memmove)),
         function("_memset", static_cast<void* (*)(void*, int, Size)>(&std::memset)),
         function("_memset_pattern16", &darwin_memset_pattern16),
         function("_bzero", &darwin_bzero),
         function("___bzero", &darwin_bzero),
         function("_memcmp", static_cast<int (*)(const void*, const void*, Size)>(&std::memcmp)),
         function("_memchr", static_cast<void* (*)(void*, int, Size)>(&std::memchr)),
         function("_wmemchr",
                  static_cast<const wchar_t* (*)(const wchar_t*, wchar_t, Size)>(&std::wmemchr)),
         function("_wmemcmp", &std::wmemcmp),
         function("_strlen", static_cast<Size (*)(const char*)>(&std::strlen)),
         function("_strnlen", static_cast<Size (*)(const char*, Size)>(&::strnlen)),
         function("_wcslen", static_cast<Size (*)(const wchar_t*)>(&std::wcslen)),
         function("_strcmp", static_cast<int (*)(const char*, const char*)>(&std::strcmp)),
         function("_strncmp", static_cast<int (*)(const char*, const char*, Size)>(&std::strncmp)),
         function("_strchr", static_cast<char* (*)(char*, int)>(&std::strchr)),
         function("_strrchr", static_cast<char* (*)(char*, int)>(&std::strrchr)),
         function("_strstr", static_cast<char* (*)(char*, const char*)>(&std::strstr)),
         function("_strcpy", static_cast<char* (*)(char*, const char*)>(&std::strcpy)),
         function("_strncpy", static_cast<char* (*)(char*, const char*, Size)>(&std::strncpy)),
         function("_strcat", static_cast<char* (*)(char*, const char*)>(&std::strcat)),
         function("_strncat", static_cast<char* (*)(char*, const char*, Size)>(&std::strncat)),
         function("_atoi", &darwin::decimal_int),
         function("_atol", &darwin::decimal_long),
         function("_strtonum", &darwin::parse_bounded_integer),
         function("_wcstol", &darwin::parse_wide_long),
         function("_wcstoll", &darwin::parse_wide_long_long),
         function("_wcstoul", &darwin::parse_wide_unsigned_long),
         function("_wcstoull", &darwin::parse_wide_unsigned_long_long),
         function("_arc4random", static_cast<u32 (*)()>(&::arc4random)),
         function("_strtol", &darwin::parse_long),
         function("_strtoll", &darwin::parse_long_long),
         function("_strtoul", &darwin::parse_unsigned_long),
         function("_strtoull", &darwin::parse_unsigned_long_long),
         function("_newlocale", &darwin::create_numeric_locale),
         function("_freelocale", &darwin::free_numeric_locale),
         function("_strtof_l", &darwin::parse_locale_float),
         function("_strtod_l", &darwin::parse_locale_double),
         function("_strtold_l", &darwin::parse_locale_long_double),
         function("_malloc", &darwin::allocate),
         function("_aligned_alloc", &darwin_aligned_alloc),
         function("_calloc", &darwin::allocate_zeroed),
         function("_realloc", &darwin::resize_allocation),
         function("_free", static_cast<void (*)(void*)>(&std::free)),
         function("_arc4random_buf", &::arc4random_buf),
         function("_arc4random_uniform", &::arc4random_uniform)});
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

using platform::NativeLibrary;

constexpr std::string_view class_prefix = "_OBJC_CLASS_$_";
constexpr std::string_view metaclass_prefix = "_OBJC_METACLASS_$_";
constexpr std::string_view native_class_prefix = "._OBJC_CLASS_";
// GNUstep's GSPrintf accepts a host FILE*. It is not a macOS framework export.
constexpr std::string_view gnustep_printf = "GSPrintf";

std::uintptr_t resolve_framework(std::string_view name, const NativeLibrary& library,
                                 bool require_class_export)
{
    const bool metaclass = name.starts_with(metaclass_prefix);
    if (metaclass || name.starts_with(class_prefix))
    {
        const std::string class_name(
            name.substr(metaclass ? metaclass_prefix.size() : class_prefix.size()));
        if (require_class_export &&
            !library.own_export((std::string(native_class_prefix) + class_name).c_str()))
        {
            return 0;
        }
        const auto cls = objc::gnu::lookup_class(class_name.c_str());
        return reinterpret_cast<std::uintptr_t>(
            cls && metaclass ? object_getClass(reinterpret_cast<::id>(cls)) : cls);
    }
    if (!name.starts_with('_'))
    {
        return 0;
    }
    const auto native_name = name.substr(1);
    return native_name == gnustep_printf ? 0 : library.own_export(std::string(native_name).c_str());
}

std::uintptr_t resolve_native(std::string_view name, void* context)
{
    return resolve_framework(name, *static_cast<const NativeLibrary*>(context), false);
}

// Foundation-backed data, including the Carbon keyboard-layout property.
const std::uint8_t* cf_data_bytes(::id data)
{
    return data ? message<const std::uint8_t*>(data, "bytes") : nullptr;
}

long cf_array_count(::id array)
{
    return static_cast<long>(message<unsigned long>(array, "count"));
}

const void* cf_array_value_at_index(::id array, long index)
{
    return message<::id>(array, "objectAtIndex:", static_cast<unsigned long>(index));
}

long cf_error_code(::id error)
{
    return message<long>(error, "code");
}

std::int32_t iopm_copy_assertions_by_process(const void** assertions_by_pid) noexcept
{
    constexpr auto bad_argument = static_cast<std::int32_t>(0xe00002c2U);
    constexpr auto not_found = static_cast<std::int32_t>(0xe00002f0U);
    // Match the missing-powerd path. No output dictionary is transferred.
    return assertions_by_pid ? not_found : bad_argument;
}

const void* sc_dynamic_store_copy_console_user(const void*, std::uint32_t*, std::uint32_t*) noexcept
{
    // No guest console session is registered. The launcher's identity is unrelated.
    return nullptr;
}

void append_native_exports(const NativeLibrary& library, std::vector<std::string>& names)
{
    for (const auto& name : library.exported_symbols())
    {
        if (name.starts_with(native_class_prefix))
        {
            const auto cls = name.substr(native_class_prefix.size());
            names.push_back(std::string(class_prefix) + cls);
            names.push_back(std::string(metaclass_prefix) + cls);
        }
        else if (name != gnustep_printf && !name.starts_with('.') && !name.starts_with("_OBJC_") &&
                 !name.starts_with("__objc_"))
        {
            names.push_back("_" + name);
        }
    }
}

void append_class(std::vector<macho::HostSymbol>& exports, std::string_view symbol,
                  std::string_view metaclass_symbol, Class cls)
{
    if (!cls)
    {
        const std::string name(symbol.substr(class_prefix.size()));
        std::fprintf(stderr, "host image class %s is not registered\n", name.c_str());
        std::abort();
    }
    exports.push_back({symbol, reinterpret_cast<std::uintptr_t>(cls)});
    exports.push_back({metaclass_symbol, reinterpret_cast<std::uintptr_t>(
                                             object_getClass(objc::gnu::as_object(cls)))});
}

void append_class(std::vector<macho::HostSymbol>& exports, std::string_view symbol,
                  std::string_view metaclass_symbol)
{
    const std::string name(symbol.substr(class_prefix.size()));
    append_class(exports, symbol, metaclass_symbol, objc::gnu::lookup_class(name.c_str()));
}

void append_core_foundation_classes(std::vector<macho::HostSymbol>& exports)
{
    // Intel guests can bind these Foundation classes through CoreFoundation.
    append_class(exports, "_OBJC_CLASS_$_NSArray", "_OBJC_METACLASS_$_NSArray");
    append_class(exports, "_OBJC_CLASS_$_NSData", "_OBJC_METACLASS_$_NSData");
    append_class(exports, "_OBJC_CLASS_$_NSDate", "_OBJC_METACLASS_$_NSDate");
    append_class(exports, "_OBJC_CLASS_$_NSDictionary", "_OBJC_METACLASS_$_NSDictionary");
    append_class(exports, "_OBJC_CLASS_$_NSException", "_OBJC_METACLASS_$_NSException");
    append_class(exports, "_OBJC_CLASS_$_NSInputStream", "_OBJC_METACLASS_$_NSInputStream");
    append_class(exports, "_OBJC_CLASS_$_NSInvocation", "_OBJC_METACLASS_$_NSInvocation");
    append_class(exports, "_OBJC_CLASS_$_NSLocale", "_OBJC_METACLASS_$_NSLocale");
    append_class(exports, "_OBJC_CLASS_$_NSMutableArray", "_OBJC_METACLASS_$_NSMutableArray");
    append_class(exports, "_OBJC_CLASS_$_NSMutableDictionary",
                 "_OBJC_METACLASS_$_NSMutableDictionary");
    append_class(exports, "_OBJC_CLASS_$_NSMutableSet", "_OBJC_METACLASS_$_NSMutableSet");
    append_class(exports, "_OBJC_CLASS_$_NSSet", "_OBJC_METACLASS_$_NSSet");
    append_class(exports, "_OBJC_CLASS_$_NSURL", "_OBJC_METACLASS_$_NSURL");
    append_class(exports, "_OBJC_CLASS_$_NSUserDefaults", "_OBJC_METACLASS_$_NSUserDefaults");
}

struct Tables
{
    Tables()
    {
        logic_compat_install_item_provider_data();
        system.push_back(function("dyld_stub_binder", &dyld_stub_binder));
        system.push_back(function("__Unwind_RaiseException", &_Unwind_RaiseException));
        system.push_back(function("__Unwind_Resume", &_Unwind_Resume));
        system.push_back(function("__Unwind_DeleteException", &_Unwind_DeleteException));
        // Registered guest frames use contexts created and interpreted by the host unwinder.
        system.push_back(function("__Unwind_GetIP", &_Unwind_GetIP));
        system.push_back(function("__Unwind_SetIP", &_Unwind_SetIP));
        system.push_back(function("__Unwind_SetGR", &_Unwind_SetGR));
        system.push_back(function("__Unwind_GetRegionStart", &_Unwind_GetRegionStart));
        system.push_back(
            function("__Unwind_GetLanguageSpecificData", &_Unwind_GetLanguageSpecificData));
        // The process and descriptors are the host's; errno is Darwin's.
        system.push_back(function("_getpid", &logic_compat_darwin_getpid));
        system.push_back(function("_geteuid", &logic_compat_darwin_geteuid));
        system.push_back(function("_mach_absolute_time", &darwin::mach_absolute_time));
        system.push_back(function("_mach_timebase_info", &darwin::mach_timebase_info));
        system.push_back(function("_os_unfair_lock_lock", &unfair_lock_lock));
        system.push_back(function("_os_unfair_lock_unlock", &unfair_lock_unlock));
        system.push_back(function("_mmap", &GuestMappings::map));
        system.push_back(function("_mprotect", &GuestMappings::protect));
        system.push_back(function("_munmap", &GuestMappings::unmap));
        if (GuestThreadKeys::identity_available())
        {
            system.push_back(function("_pthread_self", &GuestThreadKeys::self));
            system.push_back(function("_pthread_mach_thread_np", &GuestThreadKeys::mach_thread));
            system.push_back(
                function("_pthread_from_mach_thread_np", &GuestThreadKeys::from_mach_thread));
        }
        system.push_back(function("_pthread_mutex_lock", &darwin::mutex_lock));
        system.push_back(function("_pthread_key_create", &GuestThreadKeys::create));
        system.push_back(function("_pthread_key_init_np", &GuestThreadKeys::init_reserved));
        system.push_back(function("_pthread_key_delete", &GuestThreadKeys::remove));
        system.push_back(function("_pthread_getspecific", &GuestThreadKeys::get));
        system.push_back(function("_pthread_setspecific", &GuestThreadKeys::set));
        system.push_back(function("_pthread_mutex_unlock", &darwin::mutex_unlock));
        system.push_back(function("_pthread_cond_wait$NOCANCEL", &darwin::condition_wait_nocancel));
        system.push_back(function("_pthread_cond_broadcast", &darwin::condition_broadcast));
        system.push_back(function("_pow", &darwin::power));
        system.push_back(function("___fpclassifyd", &darwin::classify_double));
        // Host libm shares Darwin's prototypes and convention; HostMath discards math errno.
        system.push_back(function("_cos", &darwin::HostMath<f64(f64), ::cos>::call));
        system.push_back(function("_cosf", &darwin::HostMath<f32(f32), ::cosf>::call));
        system.push_back(function("_cosl", &darwin::HostMath<fext(fext), ::cosl>::call));
        system.push_back(function("_sin", &darwin::HostMath<f64(f64), ::sin>::call));
        system.push_back(function("_sinf", &darwin::HostMath<f32(f32), ::sinf>::call));
        system.push_back(function("_sinl", &darwin::HostMath<fext(fext), ::sinl>::call));
        system.push_back(function("_exp", &darwin::HostMath<f64(f64), ::exp>::call));
        system.push_back(function("_expf", &darwin::HostMath<f32(f32), ::expf>::call));
        system.push_back(function("_expl", &darwin::HostMath<fext(fext), ::expl>::call));
        system.push_back(function("_exp2", &darwin::HostMath<f64(f64), ::exp2>::call));
        system.push_back(function("_exp2f", &darwin::HostMath<f32(f32), ::exp2f>::call));
        system.push_back(function("_exp2l", &darwin::HostMath<fext(fext), ::exp2l>::call));
        system.push_back(function("_log", &darwin::HostMath<f64(f64), ::log>::call));
        system.push_back(function("_logf", &darwin::HostMath<f32(f32), ::logf>::call));
        system.push_back(function("_logl", &darwin::HostMath<fext(fext), ::logl>::call));
        system.push_back(function("_log10", &darwin::HostMath<f64(f64), ::log10>::call));
        system.push_back(function("_log10f", &darwin::HostMath<f32(f32), ::log10f>::call));
        system.push_back(function("_log10l", &darwin::HostMath<fext(fext), ::log10l>::call));
        system.push_back(function("_log2", &darwin::HostMath<f64(f64), ::log2>::call));
        system.push_back(function("_log2f", &darwin::HostMath<f32(f32), ::log2f>::call));
        system.push_back(function("_log2l", &darwin::HostMath<fext(fext), ::log2l>::call));
        system.push_back(function("_fmod", &darwin::HostMath<f64(f64, f64), ::fmod>::call));
        system.push_back(function("_fmodf", &darwin::HostMath<f32(f32, f32), ::fmodf>::call));
        system.push_back(function("_fmodl", &darwin::HostMath<fext(fext, fext), ::fmodl>::call));
        system.push_back(
            function("_remainder", &darwin::HostMath<f64(f64, f64), ::remainder>::call));
        system.push_back(
            function("_remainderf", &darwin::HostMath<f32(f32, f32), ::remainderf>::call));
        system.push_back(
            function("_remainderl", &darwin::HostMath<fext(fext, fext), ::remainderl>::call));
        // glibc never sets errno in these.
        system.push_back(function("_fma", static_cast<f64 (*)(f64, f64, f64)>(&::fma)));
        system.push_back(function("_fmaf", static_cast<f32 (*)(f32, f32, f32)>(&::fmaf)));
        system.push_back(function("_fmal", static_cast<fext (*)(fext, fext, fext)>(&::fmal)));
        system.push_back(function("_ceill", static_cast<fext (*)(fext)>(&::ceill)));
        system.push_back(function("_floorl", static_cast<fext (*)(fext)>(&::floorl)));
        system.push_back(function("_truncl", static_cast<fext (*)(fext)>(&::truncl)));
        system.push_back(function("_roundl", static_cast<fext (*)(fext)>(&::roundl)));
        system.push_back(function("_rintl", static_cast<fext (*)(fext)>(&::rintl)));
        system.push_back(function("_nearbyintl", static_cast<fext (*)(fext)>(&::nearbyintl)));
        system.push_back(function("___divti3", &darwin::divide_i128));
        system.push_back(function("___modti3", &darwin::remainder_i128));
        system.push_back(function("___udivti3", &darwin::divide_u128));
        system.push_back(function("___umodti3", &darwin::remainder_u128));
        system.push_back(function("___truncsfhf2", &darwin::truncate_to_half));
        system.push_back(function("_write", &logic_compat_darwin_write));
        system.push_back(function("_close", &darwin::close_descriptor));
        system.push_back(function("_open", &darwin::open_path));
        system.push_back(function("_fchown", &darwin::change_descriptor_owner));
        system.push_back(function("_stat$INODE64", &darwin::file_status));
        system.push_back(function("_lstat$INODE64", &darwin::link_status));
        system.push_back(function("_fstat$INODE64", &darwin::descriptor_status));
        system.push_back(function("_statfs$INODE64", &darwin::filesystem_status));
        system.push_back(function("_getxattr", &darwin::get_extended_attribute));
        system.push_back(function("_removexattr", &darwin::remove_extended_attribute));
        system.push_back(function("_mkdtemp", &darwin::create_temporary_directory));
        system.push_back(function("_mkstemps", &darwin::create_temporary_file));
        system.push_back(function("_fopen", &darwin::open_stream));
        system.push_back(function("_fclose", &darwin::close_stream));
        system.push_back(function("_fileno", &darwin::stream_descriptor));
        system.push_back(function("_fread", &darwin::read_stream));
        system.push_back(function("_fwrite", &darwin::write_stream));
        system.push_back(function("_fputc", &darwin::put_character));
        system.push_back(function("_fputs", &darwin::put_string));
        system.push_back(function("_putchar", &darwin::put_stdout_character));
        system.push_back(function("_puts", &darwin::put_line));
        system.push_back(function("_printf", &darwin::print_stdout));
        system.push_back(function("_vprintf", &darwin::vprint_stdout));
        system.push_back(function("_fprintf", &darwin::print_stream));
        system.push_back(function("_snprintf", &darwin::print_string));
        system.push_back(function("_vsnprintf", &darwin::vprint_string));
        system.push_back(function("_asprintf", &darwin::print_allocated_string));
        system.push_back(function("_vasprintf", &darwin::vprint_allocated_string));
        system.push_back(function("_syslog$DARWIN_EXTSN", &darwin::syslog_ext));
        system.push_back(function("_vfprintf", &darwin::vprint_stream));
        system.push_back(function("_vsnprintf", &darwin::vprint_string));
        system.push_back(function("_asprintf", &darwin::print_allocated_string));
        system.push_back(function("_putc", &darwin::put_character));
        system.push_back(function("_ferror", &darwin::stream_error));
        system.push_back(function("_clearerr", &darwin::clear_stream_error));
        system.push_back(function("_getc", &darwin::get_character));
        system.push_back(function("_ungetc", &darwin::unget_character));
        system.push_back(function("_getline", &darwin::read_stream_line));
        system.push_back(function("_fflush", &darwin::flush_stream));
        system.push_back(function("_flockfile", &darwin::lock_stream));
        system.push_back(function("_funlockfile", &darwin::unlock_stream));
        system.push_back(function("_feof", &darwin::stream_eof));
        system.push_back(function("_fseeko", &darwin::seek_stream));
        system.push_back(function("_ftello", &darwin::tell_stream));
        system.push_back({"___stdinp", reinterpret_cast<uptr>(&darwin::standard_input_pointer),
                          sizeof(darwin::standard_input_pointer)});
        system.push_back({"___stdoutp", reinterpret_cast<uptr>(&darwin::standard_output_pointer),
                          sizeof(darwin::standard_output_pointer)});
        system.push_back({"___stderrp", reinterpret_cast<uptr>(&darwin::standard_error_pointer),
                          sizeof(darwin::standard_error_pointer)});
        system.push_back(macho::intel_tlv_bootstrap_export());
        system.push_back(function("_fseek", &darwin::seek_stream));
        system.push_back(function("_ftell", &darwin::tell_stream));
        system.push_back(function("_rewind", &darwin::rewind_stream));
        system.push_back(function("_sscanf", &darwin::scan_string));
        append_process_vars_symbols(system);
        system.push_back(function("_dlopen", &guest_dlopen));
        system.push_back(function("_dlclose", &guest_dlclose));
        system.push_back(function("_dlerror", &guest_dlerror));
        system.push_back(function("_dlsym", &guest_dlsym));
        system.push_back(function("_dladdr", &guest_dladdr));
        system.push_back(function("_getsectiondata", &guest_getsectiondata));
        system.push_back(function("___error", &logic_compat_darwin_error));
        system.push_back(function("___cxa_atexit", &guest_cxa_atexit));
        system.push_back(function("___cxa_finalize", &guest_cxa_finalize));
        system.push_back(function("_exit", &guest_exit));
        system.push_back(function("_abort", static_cast<void (*)()>(&std::abort)));
        system.push_back(function("___assert_rtn", &logic_compat_darwin_assert_rtn));
        system.push_back(function("____mb_cur_max_l", &darwin::multibyte_max_length));
        system.push_back(function("____tolower_l", &darwin::lowercase_rune));
        system.push_back(function("____toupper_l", &darwin::uppercase_rune));
        system.push_back({"__DefaultRuneLocale",
                          reinterpret_cast<uptr>(&darwin::default_rune_locale),
                          sizeof(darwin::default_rune_locale)});
        system.push_back({"___stack_chk_guard",
                          reinterpret_cast<std::uintptr_t>(stack_guard.data()),
                          sizeof(stack_guard)});
        system.push_back(function("___stack_chk_fail", &stack_chk_fail));
        system.insert(
            system.end(),
            {{"__dispatch_main_q",
              reinterpret_cast<std::uintptr_t>(logic_compat_dispatch_main_queue())},
             {"__dispatch_source_type_timer",
              reinterpret_cast<std::uintptr_t>(logic_compat_dispatch_timer_type())},
             function("_dispatch_async", &logic_compat_dispatch_async),
             function("_dispatch_queue_attr_make_with_qos_class",
                      &logic_compat_dispatch_queue_attr_make_with_qos_class),
             function("_dispatch_queue_create", &logic_compat_dispatch_queue_create),
             function("_dispatch_after", &logic_compat_dispatch_after),
             function("_dispatch_once", &logic_compat_dispatch_once),
             function("_dispatch_once_f", &logic_compat_dispatch_once_f),
             function("_dispatch_time", &logic_compat_dispatch_time),
             function("_dispatch_walltime", &logic_compat_dispatch_walltime),
             function("_dispatch_source_create", &logic_compat_dispatch_source_create),
             function("_dispatch_source_set_event_handler",
                      &logic_compat_dispatch_source_set_event_handler),
             function("_dispatch_source_set_timer", &logic_compat_dispatch_source_set_timer),
             function("_dispatch_source_cancel", &logic_compat_dispatch_source_cancel),
             function("_dispatch_resume", &logic_compat_dispatch_resume)});
        append_shared_c_library(system);
        const auto log_exports = os_log::exports();
        system.insert(system.end(), log_exports.begin(), log_exports.end());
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
        core_foundation.push_back(objc::darwin::ns_exception_type_symbol());
        core_foundation.push_back(function("_CFRetain", &::objc_retain));
        core_foundation.push_back(function("_CFRelease", &::objc_release));
        core_foundation.push_back(function("_CFDataGetBytePtr", &cf_data_bytes));
        core_foundation.push_back(function("_CFErrorGetCode", &cf_error_code));
        core_foundation.push_back(function("_CFBooleanGetValue", &cf_boolean_value));
#ifdef LOGIC_GNUSTEP_GUI
        const auto gui = appkit::guest_exports();
        core_foundation.insert(core_foundation.end(), gui.core_foundation.begin(),
                               gui.core_foundation.end());
        core_services.insert(core_services.end(), gui.core_services.begin(),
                             gui.core_services.end());
#endif
        core_foundation.push_back(
            function("_CFStringConvertIANACharSetNameToEncoding", &cf_encoding_from_iana_name));
        core_foundation.push_back(
            function("_CFStringConvertEncodingToNSStringEncoding", &ns_string_encoding_from_cf));
        core_foundation.push_back(
            function("_CFBundleCopyInfoDictionaryInDirectory",
                     &logic_compat_cf_bundle_copy_info_dictionary_in_directory));
        core_foundation.push_back(function("_CFArrayGetCount", &cf_array_count));
        core_foundation.push_back(function("_CFArrayGetValueAtIndex", &cf_array_value_at_index));
        append_core_foundation_classes(core_foundation);
        append_class(gameplaykit, "_OBJC_CLASS_$_GKRTree", "_OBJC_METACLASS_$_GKRTree",
                     static_cast<Class>(logic_compat_gameplaykit_rtree_class()));
        append_class(itunes_library, "_OBJC_CLASS_$_ITLibrary", "_OBJC_METACLASS_$_ITLibrary",
                     static_cast<Class>(logic_compat_itunes_library_class()));
        append_class(core_data, "_OBJC_CLASS_$_NSPropertyDescription",
                     "_OBJC_METACLASS_$_NSPropertyDescription",
                     static_cast<Class>(logic_compat_coredata_property_description_class()));
        append_class(core_data, "_OBJC_CLASS_$_NSAttributeDescription",
                     "_OBJC_METACLASS_$_NSAttributeDescription",
                     static_cast<Class>(logic_compat_coredata_attribute_description_class()));
        core_foundation.push_back(
            {"___NSArray0__", reinterpret_cast<std::uintptr_t>(&empty_array), sizeof(empty_array)});
        core_foundation.push_back({"___NSDictionary0__",
                                   reinterpret_cast<std::uintptr_t>(&empty_dictionary),
                                   sizeof(empty_dictionary)});
        core_foundation.insert(core_foundation.end(), cf_bundle_keys.begin(), cf_bundle_keys.end());
        core_foundation.insert(
            core_foundation.end(),
            {{"_kCFPreferencesAnyHost",
              reinterpret_cast<std::uintptr_t>(&logic_compat_preferences_any_host), sizeof(void*)},
             {"_kCFPreferencesCurrentUser",
              reinterpret_cast<std::uintptr_t>(&logic_compat_preferences_current_user),
              sizeof(void*)},
             function("_CFPreferencesCopyAppValue", &logic_compat_preferences_copy_app_value),
             function("_CFPreferencesSetValue", &logic_compat_preferences_set_value),
             function("_CFPreferencesSynchronize", &logic_compat_preferences_synchronize)});
        images = {
            macho::HostImage{"/usr/lib/libobjc.A.dylib", objc::darwin::libobjc_symbols()},
            macho::HostImage{"/usr/lib/libSystem.B.dylib", system},
            apple_archive::image(),
            macho::HostImage{"/usr/lib/libutil.dylib", libutil_symbols},
            macho::HostImage{"/usr/lib/libutil1.0.dylib", libutil_symbols},
            macho::HostImage{
                "/System/Library/Frameworks/iTunesLibrary.framework/Versions/A/iTunesLibrary",
                itunes_library},
            macho::HostImage{
                "/System/Library/Frameworks/GameplayKit.framework/Versions/A/GameplayKit",
                gameplaykit},
#ifdef LOGIC_HAVE_BZIP2
            bzip2_image(),
#endif
            macho::HostImage{"/System/Library/Frameworks/IOKit.framework/Versions/A/IOKit", iokit},
            security::image(),
            service_management::image(),
            macho::HostImage{"/System/Library/Frameworks/SwiftUI.framework/Versions/A/SwiftUI",
                             swiftui_symbols},
            application_services::image(),
            macho::HostImage{"/System/Library/Frameworks/SystemConfiguration.framework/Versions/A/"
                             "SystemConfiguration",
                             system_configuration},
            // Sparkle's in-process framework links this library, but its
            // compression calls are in the separate delta-update helper.
            macho::HostImage{
                .install_name = "/usr/lib/libcompression.dylib", .symbols = {}, .deferred = true},
            macho::HostImage{
                "/System/Library/Frameworks/Foundation.framework/Versions/C/Foundation", foundation,
                &resolve_native, &foundation_library},
            macho::HostImage{
                "/System/Library/Frameworks/CoreFoundation.framework/Versions/A/CoreFoundation",
                core_foundation},
            macho::HostImage{"/System/Library/Frameworks/CoreData.framework/Versions/A/CoreData",
                             core_data},
            macho::HostImage{
                "/System/Library/Frameworks/CoreServices.framework/Versions/A/CoreServices",
                core_services},
        };
#ifdef LOGIC_GNUSTEP_GUI
        images.push_back({"/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit",
                          gui.appkit, &resolve_native, &*appkit_library});
        images.push_back({"/System/Library/Frameworks/Cocoa.framework/Versions/A/Cocoa", gui.appkit,
                          &resolve_cocoa, this});
        images.push_back(
            {"/System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics",
             gui.core_graphics});
        append_class(quartz, "_OBJC_CLASS_$_QCView", "_OBJC_METACLASS_$_QCView");
        images.push_back({"/System/Library/Frameworks/Quartz.framework/Versions/A/Quartz", quartz});
        append_class(quartz_core, "_OBJC_CLASS_$_CABasicAnimation",
                     "_OBJC_METACLASS_$_CABasicAnimation");
        append_class(quartz_core, "_OBJC_CLASS_$_CAShapeLayer", "_OBJC_METACLASS_$_CAShapeLayer");
        images.push_back(
            {"/System/Library/Frameworks/QuartzCore.framework/Versions/A/QuartzCore", quartz_core});
        images.push_back(
            {"/System/Library/Frameworks/Carbon.framework/Versions/A/Carbon", gui.carbon});
        images.push_back(
            {"/System/Library/Frameworks/ImageIO.framework/Versions/A/ImageIO", gui.image_io});
        append_class(webkit, "_OBJC_CLASS_$_WKWebView", "_OBJC_METACLASS_$_WKWebView");
        append_class(webkit, "_OBJC_CLASS_$_WKWebViewConfiguration",
                     "_OBJC_METACLASS_$_WKWebViewConfiguration");
        append_class(webkit, "_OBJC_CLASS_$_WKUserScript", "_OBJC_METACLASS_$_WKUserScript");
        append_class(webkit, "_OBJC_CLASS_$_WKUserContentController",
                     "_OBJC_METACLASS_$_WKUserContentController");
        append_class(webkit, "_OBJC_CLASS_$_WKContentRuleListStore",
                     "_OBJC_METACLASS_$_WKContentRuleListStore");
        append_class(webkit, "_OBJC_CLASS_$_WebView", "_OBJC_METACLASS_$_WebView");
        append_class(webkit, "_OBJC_CLASS_$_WebPreferences", "_OBJC_METACLASS_$_WebPreferences");
        images.push_back({"/System/Library/Frameworks/WebKit.framework/Versions/A/WebKit", webkit});
#endif
    }

#ifdef LOGIC_GNUSTEP_GUI
    static std::uintptr_t resolve_cocoa(std::string_view name, void* context)
    {
        const auto& tables = *static_cast<const Tables*>(context);
        // A class registered by another library is not a Cocoa re-export.
        const auto address = resolve_framework(name, *tables.appkit_library, true);
        return address ? address : resolve_framework(name, tables.foundation_library, true);
    }
#endif

    void append_stub_exports(const macho::HostImage& image, std::vector<std::string>& names) const
    {
        if (image.resolve == &resolve_native)
        {
            append_native_exports(*static_cast<const NativeLibrary*>(image.context), names);
        }
#ifdef LOGIC_GNUSTEP_GUI
        else if (image.resolve == &resolve_cocoa)
        {
            append_native_exports(*appkit_library, names);
            append_native_exports(foundation_library, names);
        }
#endif
    }

    NativeLibrary foundation_library{"libgnustep-base.so.1.32"};
    const std::array<macho::HostSymbol, 1> foundation{macho::HostSymbol{
        "_NSZeroRect", reinterpret_cast<uptr>(ns_zero_rect.data()), sizeof(ns_zero_rect)}};
    const std::array<std::uint64_t, 8> stack_guard = make_stack_chk_guard();
    const std::array<macho::HostSymbol, 1> libutil_symbols{
        function("_expand_number", &libutil::expand_number)};
    std::vector<macho::HostSymbol> system;
    std::vector<macho::HostSymbol> core_foundation;
    std::vector<macho::HostSymbol> core_data;
    std::vector<macho::HostSymbol> gameplaykit;
    std::vector<macho::HostSymbol> itunes_library;
    // The exported symbols name pointer slots, owned for the lifetime of the host images.
    ::id const empty_array = message<::id>(class_object("NSArray"), "new");
    ::id const empty_dictionary = message<::id>(class_object("NSDictionary"), "new");
    ::id const bundle_executable_key = retained_string("CFBundleExecutable");
    ::id const bundle_identifier_key = retained_string("CFBundleIdentifier");
    ::id const bundle_name_key = retained_string("CFBundleName");
    ::id const bundle_version_key = retained_string("CFBundleVersion");
    const std::array<macho::HostSymbol, 4> cf_bundle_keys{
        macho::HostSymbol{"_kCFBundleExecutableKey",
                          reinterpret_cast<std::uintptr_t>(&bundle_executable_key), sizeof(::id)},
        macho::HostSymbol{"_kCFBundleIdentifierKey",
                          reinterpret_cast<std::uintptr_t>(&bundle_identifier_key), sizeof(::id)},
        macho::HostSymbol{"_kCFBundleNameKey", reinterpret_cast<std::uintptr_t>(&bundle_name_key),
                          sizeof(::id)},
        macho::HostSymbol{"_kCFBundleVersionKey",
                          reinterpret_cast<std::uintptr_t>(&bundle_version_key), sizeof(::id)}};
    const std::array<macho::HostSymbol, 1> iokit{
        function("_IOPMCopyAssertionsByProcess", &iopm_copy_assertions_by_process)};
    const std::array<macho::HostSymbol, 1> system_configuration{
        function("_SCDynamicStoreCopyConsoleUser", &sc_dynamic_store_copy_console_user)};
    const std::array<macho::HostSymbol, 1> swiftui_symbols{
        function("_$s7SwiftUI9UnitPointV6centerACvgZ", &swiftui::unit_point_center)};
    ::id const uti_application = retained_string("com.apple.application");
    ::id const uti_bundle = retained_string("com.apple.bundle");
    ::id const uti_png = retained_string("public.png");
    std::vector<macho::HostSymbol> core_services{
        {"_kUTTypeApplication", reinterpret_cast<std::uintptr_t>(&uti_application), sizeof(::id)},
        {"_kUTTypeBundle", reinterpret_cast<std::uintptr_t>(&uti_bundle), sizeof(::id)},
        {"_kUTTypePNG", reinterpret_cast<std::uintptr_t>(&uti_png), sizeof(::id)},
    };
#ifdef LOGIC_GNUSTEP_GUI
    std::optional<NativeLibrary> appkit_library{std::in_place, "libgnustep-gui.so.0.33"};
    std::vector<macho::HostSymbol> quartz;
    std::vector<macho::HostSymbol> quartz_core;
    std::vector<macho::HostSymbol> webkit;
#endif
    std::vector<macho::HostImage> images;
};

// GNUstep keeps per-user state under the home directory. Guests get a home of
// their own, so nothing is written to the real one.
void contain_user_state()
{
    if (std::getenv("GNUSTEP_HOME"))
    {
        return;
    }
    std::filesystem::path home;
    if (const char* const chosen = std::getenv("LOGIC_COMPAT_HOME"); chosen && *chosen)
    {
        home = chosen;
    }
    else if (const char* const state = std::getenv("XDG_STATE_HOME"); state && *state)
    {
        home = std::filesystem::path(state) / "logic-compat";
    }
    else if (const char* const user = std::getenv("HOME"); user && *user)
    {
        home = std::filesystem::path(user) / ".local/state/logic-compat";
    }
    else
    {
        std::fputs("cannot choose a home directory for guests: set LOGIC_COMPAT_HOME\n", stderr);
        std::abort();
    }
    std::error_code status;
    std::filesystem::create_directories(home, status);
    setenv("GNUSTEP_HOME", home.c_str(), 1);
    // GNUstep copied the environment when it was loaded, before this change.
    char* arguments[] = {program_invocation_name, nullptr};
    message<void>(class_object("NSProcessInfo"),
                  "initializeWithArguments:count:environment:", arguments, 1, environ);
}

const Tables& tables()
{
    static const auto* const instance = []
    {
        contain_user_state();
        if (const char* const home = std::getenv("GNUSTEP_HOME"); home && *home)
        {
            std::error_code error;
            const auto absolute_home = std::filesystem::absolute(home, error);
            if (!error)
            {
                logic_compat_preferences_set_home(absolute_home.c_str());
            }
        }
        return new Tables;
    }();
    return *instance;
}

} // namespace

// GNUstep derives its main bundle from the host process. The guest's is the
// .app containing its executable, or else the executable's directory.
void set_main_executable(const std::filesystem::path& path)
{
#ifdef LOGIC_GNUSTEP_GUI
    appkit::set_application_executable(path);
#endif
    const auto info = bundle_info(path);
    const auto directory = info && *info ? (*info)->bundle_path : path.parent_path();
    application_services::set_guest_process_display_name(
        info && *info && (*info)->display_name ? *(*info)->display_name : path.filename().string());
    const ::id text =
        message<::id>(class_object("NSString"), "stringWithUTF8String:", directory.c_str());
    main_bundle =
        message<::id>(message<::id>(class_object("NSBundle"), "alloc"), "initWithPath:", text);
    class_replaceMethod(object_getClass(class_object("NSBundle")), sel_registerName("mainBundle"),
                        reinterpret_cast<IMP>(reinterpret_cast<void (*)()>(&guest_main_bundle)),
                        "@16@0:8");
}

auto host_images() -> std::span<const macho::HostImage>
{
    return tables().images;
}

void prepare_guest_process(int argc, char** argv)
{
    // GNUstep read the launcher's command line when it loaded. AppKit treats
    // arguments as documents to open, and defaults are parsed from them.
    char* no_environment[] = {nullptr};
    message<void>(class_object("NSProcessInfo"), "initializeWithArguments:count:environment:", argv,
                  argc, environ ? environ : no_environment);
    logic_compat_dispatch_prepare();
#ifdef LOGIC_GNUSTEP_GUI
    appkit::prepare();
#endif
}

auto host_image_stubs() -> std::vector<std::pair<std::string, std::string>>
{
    std::vector<std::pair<std::string, std::string>> stubs;
    for (const auto& image : tables().images)
    {
        std::vector<std::string> names;
        for (const auto& symbol : image.symbols)
        {
            names.emplace_back(symbol.name);
        }
        tables().append_stub_exports(image, names);
        std::ranges::sort(names);
        names.erase(std::ranges::unique(names).begin(), names.end());
        std::vector<macho::HostSymbol> symbols;
        for (const auto& name : names)
        {
            symbols.push_back({name, 1});
        }
        stubs.emplace_back(std::filesystem::path(image.install_name).filename().string() + ".tbd",
                           macho::text_stub({image.install_name, symbols}));
    }
    return stubs;
}

} // namespace logic_compat::runtime
