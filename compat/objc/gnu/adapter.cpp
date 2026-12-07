// SPDX-License-Identifier: GPL-3.0-or-later
// Runs Apple-ABI guest images on the GNUstep Objective-C runtime (libobjc2),
// so that a native Foundation (GNUstep base) serves them. Guest class records
// are converted into runtime classes; the records themselves are not class
// objects, so every guest reference to one is rewritten.
#include "../darwin/runtime_internal.hpp"
#include "exception_internal.hpp"
#include "ivar_ownership.h"
#ifdef LOGIC_GNUSTEP_GUI
#include "text_field_alignment.hpp"
#endif

#include <logic_compat/objc/gnu/runtime_api.hpp>
#include <logic_compat/objc/image_notifications.hpp>

#include <algorithm>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cxxabi.h>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace logic_compat::objc::darwin
{
namespace
{

using GnuClass = ::Class;
using GnuId = ::id;
using GnuSel = ::SEL;

[[noreturn]] void fatal(const char* message, const char* detail = "")
{
    std::fprintf(stderr, "Objective-C: %s%s\n", message, detail);
    std::abort();
}

GnuClass gnu(Class cls)
{
    return reinterpret_cast<GnuClass>(cls);
}

Class handle(GnuClass cls)
{
    return reinterpret_cast<Class>(cls);
}

GnuId gnu(Id object)
{
    return reinterpret_cast<GnuId>(object);
}

using gnu::message;

// A guest method reached through a selector typed by the framework, with a
// differently spelled encoding and no inherited method to copy it from, is
// still the right method: guests and frameworks agree on the C signature.
IMP accept_type_mismatch(GnuClass, GnuSel, struct objc_slot2* slot)
{
    return slot->method;
}

struct Adapter
{
    Adapter()
    {
#ifdef LOGIC_GNUSTEP_GUI
        gnu::prepare_text_field_alignment();
#endif
        root = gnu::lookup_class("NSObject");
        pool = gnu::lookup_class("NSAutoreleasePool");
        if (!root || !pool)
        {
            fatal("GNUstep base is not loaded: NSObject or NSAutoreleasePool is missing");
        }
        _objc_selector_type_mismatch2 = &accept_type_mismatch;
    }

    // The runtime class for a guest record, or the pointer itself.
    [[nodiscard]] GnuClass resolve(Class cls) const
    {
        const auto found = converted.find(cls);
        return found == converted.end() ? gnu(cls) : found->second;
    }

    [[nodiscard]] bool known(const void* pointer)
    {
        if (converted.contains(pointer) || runtime_classes.contains(pointer))
        {
            return true;
        }
        // Foundation registers some classes lazily, so refresh on a miss.
        std::vector<GnuClass> classes(static_cast<std::size_t>(objc_getClassList(nullptr, 0)));
        objc_getClassList(classes.data(), static_cast<int>(classes.size()));
        for (const auto cls : classes)
        {
            runtime_classes.insert(cls);
            runtime_classes.insert(object_getClass(reinterpret_cast<GnuId>(cls)));
        }
        return runtime_classes.contains(pointer);
    }

    std::mutex mutex;
    std::unordered_map<const void*, GnuClass> converted;
    std::unordered_map<GnuClass, std::vector<Ivar>> declared_ivars;
    std::unordered_set<const void*> runtime_classes;
    GnuClass root = nullptr;
    GnuClass pool = nullptr;
    GnuSel new_instance = sel_registerName("new");
    GnuSel class_object = sel_registerName("class");
    GnuSel is_kind_of_class = sel_registerName("isKindOfClass:");
    GnuSel responds_to_selector = sel_registerName("respondsToSelector:");
};

Adapter& adapter()
{
    static auto* const instance = new Adapter;
    return *instance;
}

constinit void* empty_cache[2] = {};

std::size_t aligned(std::size_t offset, std::size_t alignment)
{
    return (offset + alignment - 1) & ~(alignment - 1);
}

// The runtime's ivar placement, reproduced so that a layout the compiler
// fixed at compile time can be checked before anything is registered.
struct Layout
{
    std::size_t size;
    // True while the chain is this image's classes directly above NSObject:
    // clang then uses constant ivar offsets that cannot be corrected.
    bool compiled_offsets_are_constant;
};

auto qualified_ivar_names(const Adapter& state, std::span<const detail::StagedClass> classes)
    -> std::expected<std::unordered_set<std::string_view>, std::string>
{
    std::unordered_set<std::string_view> qualified_names;
    std::unordered_map<Class, std::unordered_map<std::string_view, bool>> fields;
    for (const auto& record : classes)
    {
        auto& own = fields[record.cls];
        for (const auto& ivar : record.ivars)
        {
            const std::string_view name = ivar.name;
            const bool qualified = ivar.ownership != logic_ivar_unqualified;
            if (qualified)
            {
                if (name.empty())
                {
                    return std::unexpected("unnamed qualified ivar in " + std::string(record.name));
                }
                qualified_names.insert(name);
            }
            if (name.empty())
            {
                continue;
            }
            auto cls = record.cls;
            for (; cls && fields.contains(cls); cls = cls->superclass)
            {
                const auto& declared = fields.at(cls);
                const auto found = declared.find(name);
                if (found != declared.end() && (qualified || found->second))
                {
                    return std::unexpected("shadowed qualified ivar " + std::string(name) + " in " +
                                           std::string(record.name));
                }
            }
            const auto native =
                cls ? class_getInstanceVariable(state.resolve(cls), ivar.name) : nullptr;
            if (native && (qualified || logic_objc_ivar_has_ownership(native)))
            {
                return std::unexpected("shadowed qualified ivar " + std::string(name) + " in " +
                                       std::string(record.name));
            }
            own.emplace(name, qualified);
        }
    }
    return qualified_names;
}

GnuSel selector(const char* name)
{
    return sel_registerName(name);
}

Protocol* ensure_protocol(const detail::StagedImage& image, std::string_view name, unsigned depth)
{
    const std::string terminated(name);
    if (auto* const existing = objc_getProtocol(terminated.c_str()))
    {
        return existing;
    }
    const auto staged = std::ranges::find(image.protocols, name, &detail::StagedProtocol::name);
    auto* const protocol = staged == image.protocols.end() || depth > 32
                               ? nullptr
                               : objc_allocateProtocol(terminated.c_str());
    if (!protocol)
    {
        return nullptr;
    }
    for (const auto inherited : staged->inherited)
    {
        if (auto* const parent = ensure_protocol(image, inherited, depth + 1))
        {
            protocol_addProtocol(protocol, parent);
        }
    }
    objc_registerProtocol(protocol);
    return protocol;
}

// The runtime dispatches on selector name and type encoding together, and
// Apple's compiler spells some encodings differently (BOOL, struct names). A
// method that overrides one the class already has or inherits is therefore
// registered with the existing encoding; otherwise a typed send from the
// framework would keep reaching the method it was meant to replace.
// `existing` is the class to consult: the superclass while cls is being built.
void add_methods(GnuClass cls, GnuClass existing, std::span<const detail::MethodRecord> methods)
{
    for (const auto& method : methods)
    {
        const auto name = selector(method.selector);
        const auto overridden = existing ? class_getInstanceMethod(existing, name) : nullptr;
        class_replaceMethod(cls, name, reinterpret_cast<IMP>(method.imp),
                            overridden ? method_getTypeEncoding(overridden) : method.types);
    }
}

void collect_load(std::vector<detail::LoadCall>& loads, GnuClass cls,
                  std::span<const detail::MethodRecord> class_methods)
{
    const auto load = std::ranges::find_if(class_methods,
                                           [](const detail::MethodRecord& method)
                                           {
                                               return std::string_view(method.selector) == "load";
                                           });
    if (load != class_methods.end())
    {
        loads.emplace_back(handle(cls), load->imp);
    }
}

} // namespace

namespace detail
{

std::expected<std::vector<LoadCall>, std::string> commit_image(const StagedImage& image)
{
    auto& state = adapter();
    const std::scoped_lock lock(state.mutex);
    std::unordered_map<Class, Layout> layouts;
    std::unordered_set<std::string_view> names;
    for (const auto& record : image.classes)
    {
        const std::string name(record.name);
        if (gnu::lookup_class(name.c_str()) || !names.insert(record.name).second ||
            state.converted.contains(record.cls))
        {
            return std::unexpected("class " + name + " is already registered");
        }
        const auto superclass = record.cls->superclass;
        Layout layout{0, false};
        if (const auto local = layouts.find(superclass); local != layouts.end())
        {
            layout = local->second;
        }
        else if (superclass)
        {
            if (!state.known(superclass))
            {
                return std::unexpected("superclass of " + name + " is not registered");
            }
            const auto parent = state.resolve(superclass);
            layout = {class_getInstanceSize(parent), parent == state.root};
        }
        for (const auto& ivar : record.ivars)
        {
            const auto offset = aligned(layout.size, ivar.alignment);
            if (layout.compiled_offsets_are_constant &&
                offset != static_cast<std::size_t>(*ivar.offset))
            {
                return std::unexpected("the compiled ivar layout of " + name +
                                       " cannot be reproduced by this runtime");
            }
            layout.size = offset + ivar.size;
        }
        if (layout.compiled_offsets_are_constant)
        {
            layout.size = std::max<std::size_t>(layout.size, record.instance_size);
        }
        layout.size = std::max(layout.size, sizeof(void*));
        layouts.emplace(record.cls, layout);
    }
    const auto qualified_names = qualified_ivar_names(state, image.classes);
    if (!qualified_names)
    {
        return std::unexpected(qualified_names.error());
    }
    for (const auto& category : image.categories)
    {
        if (!layouts.contains(category.cls) && !state.known(category.cls))
        {
            return std::unexpected("a category extends a class that is not registered");
        }
    }
    for (const auto& reference : image.protocol_references)
    {
        const auto staged =
            std::ranges::find(image.protocols, reference.second, &StagedProtocol::name);
        if (staged == image.protocols.end() &&
            !objc_getProtocol(std::string(reference.second).c_str()))
        {
            return std::unexpected("a protocol reference names an unknown protocol");
        }
    }

    for (const auto slot : image.selector_references)
    {
        *slot = reinterpret_cast<Sel>(selector(*slot));
    }
    for (const auto& protocol : image.protocols)
    {
        ensure_protocol(image, protocol.name, 0);
    }
    for (const auto& [slot, name] : image.protocol_references)
    {
        *slot = reinterpret_cast<ProtocolPrefix*>(ensure_protocol(image, name, 0));
    }
    std::vector<LoadCall> loads;
    for (const auto& record : image.classes)
    {
        const auto superclass = record.cls->superclass;
        // The name points into the image, which is never unmapped.
        const auto cls = objc_allocateClassPair(superclass ? state.resolve(superclass) : nullptr,
                                                record.name.data(), 0);
        if (!cls)
        {
            fatal("the runtime refused to create class ", record.name.data());
        }
        std::size_t unnamed = 0;
        std::vector<std::pair<std::int32_t*, std::string>> offsets;
        for (const auto& ivar : record.ivars)
        {
            const auto shift = static_cast<unsigned char>(std::countr_zero(ivar.alignment));
            const char* const type = *ivar.type ? ivar.type : "?";
            std::string name = ivar.name;
            // A superclass ivar of the same name, or no name, needs a unique one.
            if (ivar.ownership == logic_ivar_unqualified &&
                (name.empty() || class_getInstanceVariable(cls, name.c_str())))
            {
                const auto prefix = name + "$" + std::string(record.name);
                do
                {
                    name = prefix + std::to_string(unnamed++);
                } while (qualified_names->contains(name) ||
                         class_getInstanceVariable(cls, name.c_str()));
            }
            if (!class_addIvar(cls, name.c_str(), ivar.size, shift, type))
            {
                fatal("the runtime refused an ivar of class ", record.name.data());
            }
            if (ivar.ownership != logic_ivar_unqualified)
            {
                logic_objc_set_ivar_ownership(class_getInstanceVariable(cls, name.c_str()),
                                              ivar.ownership);
            }
            offsets.emplace_back(ivar.offset, std::move(name));
        }
        const auto size = layouts.find(record.cls)->second.size;
        if (const auto current = class_getInstanceSize(cls); current < size)
        {
            std::string padding_name = "$padding";
            while (qualified_names->contains(padding_name) ||
                   class_getInstanceVariable(cls, padding_name.c_str()))
            {
                padding_name += '$';
            }
            if (!class_addIvar(cls, padding_name.c_str(), size - current, 0, "?"))
            {
                fatal("the runtime refused layout padding for class ", record.name.data());
            }
        }
        const auto meta = object_getClass(reinterpret_cast<GnuId>(cls));
        const auto parent = class_getSuperclass(cls);
        add_methods(cls, parent, record.instance_methods);
        add_methods(meta, parent ? object_getClass(reinterpret_cast<GnuId>(parent)) : nullptr,
                    record.class_methods);
        for (const auto adopted : record.protocols)
        {
            if (auto* const protocol = ensure_protocol(image, adopted, 0))
            {
                class_addProtocol(cls, protocol);
            }
        }
        objc_registerClassPair(cls);
        // Read back after registration, when the runtime's layout is final.
        auto& declared = state.declared_ivars[cls];
        declared.reserve(offsets.size());
        for (const auto& [offset, name] : offsets)
        {
            const Ivar ivar = class_getInstanceVariable(cls, name.c_str());
            *offset = static_cast<std::int32_t>(ivar_getOffset(ivar));
            declared.push_back(ivar);
        }
        if (class_getInstanceSize(cls) != size)
        {
            fatal("the runtime laid out the ivars differently for class ", record.name.data());
        }
        state.converted.emplace(record.cls, cls);
        state.converted.emplace(record.meta, meta);
        state.runtime_classes.insert(cls);
        state.runtime_classes.insert(meta);
        collect_load(loads, cls, record.class_methods);
    }
    for (const auto& category : image.categories)
    {
        const auto cls = state.resolve(category.cls);
        const auto meta = object_getClass(reinterpret_cast<GnuId>(cls));
        add_methods(cls, cls, category.instance_methods);
        add_methods(meta, meta, category.class_methods);
        for (const auto adopted : category.protocols)
        {
            if (auto* const protocol = ensure_protocol(image, adopted, 0))
            {
                class_addProtocol(cls, protocol);
            }
        }
        collect_load(loads, cls, category.class_methods);
    }
    for (const auto slot : image.class_references)
    {
        *slot = handle(state.resolve(*slot));
    }
    return loads;
}

struct Super
{
    Id receiver;
    Class cls;
};

} // namespace detail

Sel sel_register(std::string_view name)
{
    return reinterpret_cast<Sel>(selector(std::string(name).c_str()));
}

Class nsobject_class()
{
    return handle(adapter().root);
}

Class lookup_class(std::string_view name)
{
    return handle(gnu::lookup_class(std::string(name).c_str()));
}

bool is_class(const void* pointer)
{
    auto& state = adapter();
    const std::scoped_lock lock(state.mutex);
    return state.known(pointer);
}

const char* class_name(Class cls)
{
    return class_getName(gnu(cls));
}

Id retain(Id object)
{
    return reinterpret_cast<Id>(objc_retain(gnu(object)));
}

void release(Id object)
{
    objc_release(gnu(object));
}

Id autorelease(Id object)
{
    return reinterpret_cast<Id>(objc_autorelease(gnu(object)));
}

void* pool_push()
{
    return objc_autoreleasePoolPush();
}

void pool_pop(void* token)
{
    if (!token)
    {
        fatal("autorelease pool token is null");
    }
    objc_autoreleasePoolPop(token);
}

extern "C"
{
    Imp logic_compat_objc_lookup_super(const detail::Super* super, GnuSel selector)
    {
        objc_super target{gnu(super->receiver), gnu(super->cls)};
        auto resolved = objc_msg_lookup_super(&target, selector);
#ifdef LOGIC_GNUSTEP_GUI
        resolved = gnu::text_field_alignment_imp(target.receiver, selector, resolved);
#endif
        return reinterpret_cast<Imp>(resolved);
    }

    // The compiler names the class whose method is running, through a
    // rewritten __objc_superrefs slot.
    Imp logic_compat_objc_lookup_super2(const detail::Super* super, GnuSel selector)
    {
        const detail::Super parent{super->receiver, handle(class_getSuperclass(gnu(super->cls)))};
        return logic_compat_objc_lookup_super(&parent, selector);
    }
}

namespace
{

namespace guest
{

GnuId opt_new(GnuClass cls)
{
    return cls ? message<GnuId>(reinterpret_cast<GnuId>(cls), adapter().new_instance) : nullptr;
}

GnuClass opt_class(GnuId object)
{
    return object ? message<GnuClass>(object, adapter().class_object) : nullptr;
}

GnuId opt_self(GnuId object)
{
    return object;
}

BOOL opt_is_kind_of_class(GnuId object, GnuClass cls)
{
    return object && message<BOOL>(object, adapter().is_kind_of_class, cls);
}

BOOL opt_responds_to_selector(GnuId object, GnuSel name)
{
    return object && message<BOOL>(object, adapter().responds_to_selector, name);
}

GnuClass get_class(const char* name)
{
    return name ? gnu::lookup_class(name) : nullptr;
}

GnuClass get_meta_class(const char* name)
{
    const auto cls = get_class(name);
    return cls ? object_getClass(reinterpret_cast<GnuId>(cls)) : nullptr;
}

Ivar* copy_ivar_list(Class cls, unsigned int* out_count)
{
    auto& state = adapter();
    const std::scoped_lock lock(state.mutex);
    const auto resolved = state.resolve(cls);
    const auto found = state.declared_ivars.find(resolved);
    if (found == state.declared_ivars.end())
    {
        return class_copyIvarList(resolved, out_count);
    }

    const auto& declared = found->second;
    Ivar* list = nullptr;
    if (!declared.empty())
    {
        list = static_cast<Ivar*>(std::malloc((declared.size() + 1) * sizeof(Ivar)));
        if (list)
        {
            std::ranges::copy(declared, list);
            list[declared.size()] = nullptr;
        }
    }
    if (out_count)
    {
        *out_count = list ? static_cast<unsigned int>(declared.size()) : 0;
    }
    return list;
}

struct ThrownObject
{
    explicit ThrownObject(GnuId value) : object(objc_retain(value))
    {
    }
    ThrownObject(const ThrownObject&) = delete;
    ~ThrownObject()
    {
        objc_release(object);
    }
    GnuId object;
};

[[noreturn]] void exception_throw(GnuId object)
{
    throw ThrownObject(object);
}

} // namespace guest

template <typename Target>
auto function(std::string_view name, Target* target) noexcept -> macho::HostSymbol
{
    return macho::host_function(name, target);
}

macho::HostSymbol class_symbol(std::string_view name, const void* cls)
{
    return {name, reinterpret_cast<std::uintptr_t>(cls), sizeof(void*)};
}

} // namespace

::id object_from_guest_throw(const std::type_info* type, void* payload) noexcept
{
    return payload && type == &typeid(guest::ThrownObject)
               ? static_cast<guest::ThrownObject*>(payload)->object
               : nullptr;
}

auto libobjc_symbols() -> std::span<const macho::HostSymbol>
{
    static const std::vector<macho::HostSymbol> symbols = []
    {
        const auto root = adapter().root;
        const auto protocol = gnu::lookup_class("Protocol");
        const auto meta = [](GnuClass cls)
        {
            return object_getClass(reinterpret_cast<GnuId>(cls));
        };
        return std::vector<macho::HostSymbol>{
            class_symbol("_OBJC_CLASS_$_NSObject", root),
            class_symbol("_OBJC_METACLASS_$_NSObject", meta(root)),
            class_symbol("_OBJC_CLASS_$_Protocol", protocol),
            class_symbol("_OBJC_METACLASS_$_Protocol", meta(protocol)),
            {"__objc_empty_cache", reinterpret_cast<std::uintptr_t>(&empty_cache),
             sizeof(empty_cache)},
            function("_objc_msgSend", &logic_compat_objc_msgSend),
            function("_objc_msgSend_stret", &logic_compat_objc_msgSend_stret),
            function("_objc_msgSend_fpret", &logic_compat_objc_msgSend_fpret),
            function("_objc_msgSend_fp2ret", &logic_compat_objc_msgSend_fp2ret),
            function("_objc_msgSendSuper", &logic_compat_objc_msgSendSuper),
            function("_objc_msgSendSuper_stret", &logic_compat_objc_msgSendSuper_stret),
            function("_objc_msgSendSuper2", &logic_compat_objc_msgSendSuper2),
            function("_objc_msgSendSuper2_stret", &logic_compat_objc_msgSendSuper2_stret),
            function("_objc_retain", &::objc_retain),
            function("_objc_release", &::objc_release),
            function("_objc_autorelease", &::objc_autorelease),
            function("__objc_rootAutorelease", &::objc_root_autorelease_np),
            function("_objc_autoreleaseReturnValue", &::objc_autoreleaseReturnValue),
            function("_objc_retainAutoreleasedReturnValue", &::objc_retainAutoreleasedReturnValue),
            function("_objc_retainAutoreleaseReturnValue", &::objc_retainAutoreleaseReturnValue),
            function("_objc_retainAutorelease", &::objc_retainAutorelease),
            // Matching only the object could consume an earlier, unrelated autorelease.
            function("_objc_unsafeClaimAutoreleasedReturnValue", &guest::opt_self),
            function("_objc_storeStrong", &::objc_storeStrong),
            function("_objc_autoreleasePoolPush", &::objc_autoreleasePoolPush),
            function("_objc_autoreleasePoolPop", &::objc_autoreleasePoolPop),
            function("_objc_alloc", &::objc_alloc),
            function("_objc_alloc_init", &::objc_alloc_init),
            function("_objc_opt_new", &guest::opt_new),
            function("_objc_opt_class", &guest::opt_class),
            function("_objc_opt_self", &guest::opt_self),
            function("_objc_opt_isKindOfClass", &guest::opt_is_kind_of_class),
            function("_objc_opt_respondsToSelector", &guest::opt_responds_to_selector),
            function("_objc_addLoadImageFunc", &add_load_image_function),
            function("_objc_getClass", &guest::get_class),
            function("_objc_lookUpClass", &guest::get_class),
            function("_objc_getMetaClass", &guest::get_meta_class),
            function("_object_getClass", &::object_getClass),
            function("_object_getClassName", &::object_getClassName),
            function("_class_getName", &::class_getName),
            function("_class_getSuperclass", &::class_getSuperclass),
            function("_class_getInstanceSize", &::class_getInstanceSize),
            function("_class_copyIvarList", &guest::copy_ivar_list),
            function("_ivar_getOffset", &::ivar_getOffset),
            function("_class_respondsToSelector", &::class_respondsToSelector),
            function("_sel_registerName", &::sel_registerName),
            function("_sel_getUid", &::sel_registerName),
            function("_sel_getName", &::sel_getName),
            function("_objc_getProperty", &::objc_getProperty),
            function("_objc_setProperty", &::objc_setProperty),
            function("_objc_setProperty_atomic", &::objc_setProperty_atomic),
            function("_objc_setProperty_nonatomic", &::objc_setProperty_nonatomic),
            function("_objc_setProperty_atomic_copy", &::objc_setProperty_atomic_copy),
            function("_objc_setProperty_nonatomic_copy", &::objc_setProperty_nonatomic_copy),
            function("_objc_copyStruct", &::objc_copyPropertyStruct),
            function("_objc_initWeak", &::objc_initWeak),
            function("_objc_storeWeak", &::objc_storeWeak),
            function("_objc_loadWeak", &::objc_loadWeak),
            function("_objc_loadWeakRetained", &::objc_loadWeakRetained),
            function("_objc_destroyWeak", &::objc_destroyWeak),
            function("_objc_copyWeak", &::objc_copyWeak),
            function("_objc_moveWeak", &::objc_moveWeak),
            function("_objc_retainBlock", &::objc_retainBlock),
            function("_objc_setAssociatedObject", &::objc_setAssociatedObject),
            function("_objc_getAssociatedObject", &::objc_getAssociatedObject),
            function("_objc_removeAssociatedObjects", &::objc_removeAssociatedObjects),
            function("_objc_sync_enter", &::objc_sync_enter),
            function("_objc_sync_exit", &::objc_sync_exit),
            function("_objc_enumerationMutation", &::objc_enumerationMutation),
            function("___objc_personality_v0", &catchall_personality),
            function("_objc_exception_throw", &guest::exception_throw),
            // Darwin forwards the C++ payload unchanged for catch (...).
            // Object pointer adjustment belongs to typed matching, not begin_catch.
            function("_objc_begin_catch", &__cxxabiv1::__cxa_begin_catch),
            function("_objc_end_catch", &__cxxabiv1::__cxa_end_catch),
            function("_objc_exception_rethrow", &__cxxabiv1::__cxa_rethrow),
            function("_objc_terminate", &std::terminate),
        };
    }();
    return symbols;
}

} // namespace logic_compat::objc::darwin
