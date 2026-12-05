// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_internal.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <ranges>
#include <span>
#include <thread>
#include <unordered_map>

namespace logic_compat::objc::darwin
{
namespace
{

using Bool = signed char;

struct MethodEntry
{
    Imp imp;
    const char* types;
};

enum class Initialization
{
    pending,
    running,
    done
};

struct ClassState
{
    Class cls;
    // For a metaclass, the class it describes; otherwise the class itself.
    Class instance_class;
    bool is_meta;
    std::string name;
    std::size_t instance_size = 0;
    std::unordered_map<Sel, MethodEntry> methods;
    std::unordered_map<Sel, Imp> cache;
    std::vector<std::string> protocols;
    std::atomic<Initialization> initialization{Initialization::pending};
    std::thread::id initializing_thread;
};

struct ProtocolState
{
    detail::ProtocolPrefix* object;
    std::vector<std::string> inherited;
};

// Unregistered compiled classes point their cache here.
constinit void* empty_cache[2] = {};

[[noreturn]] void fatal(const char* format, const char* first = "", const char* second = "")
{
    std::fputs("Objective-C: ", stderr);
    std::fprintf(stderr, format, first, second);
    std::fputc('\n', stderr);
    std::abort();
}

ClassState* state_of(Class cls)
{
    auto* const state = static_cast<ClassState*>(cls->cache[0]);
    if (!state || cls->cache[0] == empty_cache)
    {
        fatal("message or query for a class that is not registered");
    }
    return state;
}

struct Runtime
{
    Runtime();

    Sel intern(const char* name, bool stable);
    ClassState& install(Class cls, Class meta, std::string_view name, std::size_t instance_size);
    void add(ClassState& state, std::span<const detail::MethodRecord> methods);
    void flush_caches();
    Imp find(Class cls, Sel selector);
    bool conforms(std::string_view have, std::string_view want, unsigned depth = 0) const;

    // Never held while guest or method code runs.
    std::mutex mutex;
    std::condition_variable initialization_changed;
    std::unordered_map<std::string_view, Sel> selectors;
    std::deque<std::string> selector_storage;
    std::unordered_map<Class, std::unique_ptr<ClassState>> classes;
    std::unordered_map<std::string, Class> named_classes;
    std::unordered_map<std::string, ProtocolState> protocols;
    std::unordered_map<Id, std::size_t> extra_owners;
    std::mutex property_mutex;

    struct
    {
        Sel alloc, init, retain, release, autorelease, dealloc, initialize, load, copy_with_zone,
            mutable_copy_with_zone, cxx_construct, cxx_destruct, is_kind_of_class,
            responds_to_selector, new_instance, class_object;
    } sel{};
    ClassPair nsobject;
    ClassPair protocol;
};

Runtime& runtime();

Sel Runtime::intern(const char* name, bool stable)
{
    const std::string_view key(name);
    if (const auto existing = selectors.find(key); existing != selectors.end())
    {
        return existing->second;
    }
    const char* const canonical = stable ? name : selector_storage.emplace_back(key).c_str();
    selectors.emplace(std::string_view(canonical, key.size()), canonical);
    return canonical;
}

ClassState& Runtime::install(Class cls, Class meta, std::string_view name,
                             std::size_t instance_size)
{
    const auto make = [&](Class object, bool is_meta) -> ClassState&
    {
        auto state = std::make_unique<ClassState>();
        state->cls = object;
        state->instance_class = cls;
        state->is_meta = is_meta;
        state->name = name;
        state->instance_size = is_meta ? sizeof(ClassObject) : instance_size;
        object->cache[0] = state.get();
        object->cache[1] = nullptr;
        return *classes.emplace(object, std::move(state)).first->second;
    };
    make(meta, true);
    named_classes.emplace(name, cls);
    return make(cls, false);
}

void Runtime::add(ClassState& state, std::span<const detail::MethodRecord> methods)
{
    for (const auto& method : methods)
    {
        state.methods.insert_or_assign(intern(method.selector, true),
                                       MethodEntry{method.imp, method.types});
    }
}

void Runtime::flush_caches()
{
    for (auto& entry : classes)
    {
        entry.second->cache.clear();
    }
}

Imp Runtime::find(Class cls, Sel selector)
{
    auto* const state = state_of(cls);
    if (const auto cached = state->cache.find(selector); cached != state->cache.end())
    {
        return cached->second;
    }
    for (Class current = cls; current; current = current->superclass)
    {
        const auto& methods = state_of(current)->methods;
        if (const auto method = methods.find(selector); method != methods.end())
        {
            state->cache.emplace(selector, method->second.imp);
            return method->second.imp;
        }
    }
    return nullptr;
}

bool Runtime::conforms(std::string_view have, std::string_view want, unsigned depth) const
{
    if (have == want)
    {
        return true;
    }
    const auto protocol = protocols.find(std::string(have));
    return depth < 32 && protocol != protocols.end() &&
           std::ranges::any_of(
               protocol->second.inherited,
               [&](const std::string& inherited)
               {
                   return conforms(inherited, want, depth + 1);
               });
}

Id as_object(Class cls)
{
    return reinterpret_cast<Id>(cls);
}

void unrecognized_selector(Id self, Sel selector)
{
    const auto* const state = state_of(self->isa);
    std::fprintf(stderr, "Objective-C: %c[%s %s]: unrecognized selector sent to %s %p\n",
                 state->is_meta ? '+' : '-', state->name.c_str(), selector,
                 state->is_meta ? "class" : "instance", static_cast<void*>(self));
    std::abort();
}

// +initialize runs once per class, superclass first, before its first message.
// A class that does not override it runs the inherited implementation again.
void ensure_initialized(Class cls)
{
    auto* const state = state_of(cls);
    if (state->initialization.load(std::memory_order_acquire) == Initialization::done)
    {
        return;
    }
    if (cls->superclass)
    {
        ensure_initialized(cls->superclass);
    }
    auto& rt = runtime();
    Imp initialize = nullptr;
    {
        std::unique_lock lock(rt.mutex);
        for (;;)
        {
            const auto current = state->initialization.load();
            if (current == Initialization::done ||
                (current == Initialization::running &&
                 state->initializing_thread == std::this_thread::get_id()))
            {
                return;
            }
            if (current == Initialization::pending)
            {
                break;
            }
            rt.initialization_changed.wait(lock);
        }
        state->initialization = Initialization::running;
        state->initializing_thread = std::this_thread::get_id();
        initialize = rt.find(cls->isa, rt.sel.initialize);
    }
    if (initialize)
    {
        reinterpret_cast<void (*)(Class, Sel)>(initialize)(cls, rt.sel.initialize);
    }
    {
        const std::scoped_lock lock(rt.mutex);
        state->initialization.store(Initialization::done, std::memory_order_release);
    }
    rt.initialization_changed.notify_all();
}

Imp message_implementation(Class cls, Sel selector)
{
    ensure_initialized(state_of(cls)->instance_class);
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    const auto found = rt.find(cls, selector);
    return found ? found : imp(&unrecognized_selector);
}

void dispose(Id object)
{
    auto& rt = runtime();
    std::vector<Imp> destructors;
    {
        const std::scoped_lock lock(rt.mutex);
        for (Class current = object->isa; current; current = current->superclass)
        {
            const auto& methods = state_of(current)->methods;
            if (const auto method = methods.find(rt.sel.cxx_destruct); method != methods.end())
            {
                destructors.push_back(method->second.imp);
            }
        }
    }
    for (const auto destructor : destructors)
    {
        reinterpret_cast<void (*)(Id, Sel)>(destructor)(object, rt.sel.cxx_destruct);
    }
    {
        const std::scoped_lock lock(rt.mutex);
        rt.extra_owners.erase(object);
    }
    std::free(object);
}

struct ThreadPool
{
    ~ThreadPool()
    {
        drain(0);
    }

    void drain(std::size_t remaining)
    {
        while (objects.size() > remaining)
        {
            const auto object = objects.back();
            objects.pop_back();
            release(object);
        }
    }

    std::vector<Id> objects;
};

thread_local ThreadPool thread_pool;

// NSObject. Instance methods also serve class objects, whose metaclass chain
// ends at the root class; the class-method overrides differ in meaning.
namespace root
{

Id alloc(Class self, Sel)
{
    return create_instance(self);
}

Id alloc_with_zone(Class self, Sel, void*)
{
    return create_instance(self);
}

Id new_instance(Class self, Sel)
{
    auto& rt = runtime();
    return send<Id>(send<Id>(as_object(self), rt.sel.alloc), rt.sel.init);
}

Id identity(Id self, Sel)
{
    return self;
}

void nothing(Id, Sel)
{
}

Id retain(Id self, Sel)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    ++rt.extra_owners[self];
    return self;
}

void release(Id self, Sel)
{
    auto& rt = runtime();
    {
        const std::scoped_lock lock(rt.mutex);
        if (const auto owners = rt.extra_owners.find(self); owners != rt.extra_owners.end())
        {
            if (--owners->second == 0)
            {
                rt.extra_owners.erase(owners);
            }
            return;
        }
    }
    send<void>(self, rt.sel.dealloc);
}

Id autorelease(Id self, Sel)
{
    thread_pool.objects.push_back(self);
    return self;
}

unsigned long retain_count(Id self, Sel)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    const auto owners = rt.extra_owners.find(self);
    return 1 + (owners == rt.extra_owners.end() ? 0 : owners->second);
}

unsigned long unlimited_retain_count(Id, Sel)
{
    return ~0UL;
}

void dealloc(Id self, Sel)
{
    dispose(self);
}

Class instance_class(Id self, Sel)
{
    return self->isa;
}

Class instance_superclass(Id self, Sel)
{
    return self->isa->superclass;
}

Class class_superclass(Class self, Sel)
{
    return self->superclass;
}

Bool is_kind_of_class(Id self, Sel, Class cls)
{
    return is_kind_of(self->isa, cls);
}

Bool is_member_of_class(Id self, Sel, Class cls)
{
    return self->isa == cls;
}

Bool is_subclass_of_class(Class self, Sel, Class cls)
{
    return is_kind_of(self, cls);
}

Bool responds_to_selector(Id self, Sel, Sel selector)
{
    return selector && method_implementation(self->isa, selector) != nullptr;
}

Bool instances_respond_to_selector(Class self, Sel, Sel selector)
{
    return selector && method_implementation(self, selector) != nullptr;
}

Bool class_conforms(Class self, Sel, detail::ProtocolPrefix* protocol)
{
    if (!protocol || !protocol->name)
    {
        return false;
    }
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    for (Class current = self; current; current = current->superclass)
    {
        const auto& adopted = state_of(current)->protocols;
        if (std::ranges::any_of(adopted,
                                [&](const std::string& name)
                                {
                                    return rt.conforms(name, protocol->name);
                                }))
        {
            return true;
        }
    }
    return false;
}

Bool instance_conforms(Id self, Sel selector, detail::ProtocolPrefix* protocol)
{
    return class_conforms(self->isa, selector, protocol);
}

unsigned long hash(Id self, Sel)
{
    return reinterpret_cast<unsigned long>(self);
}

Bool is_equal(Id self, Sel, Id other)
{
    return self == other;
}

Bool no(Id, Sel)
{
    return false;
}

void* zone(Id, Sel)
{
    return nullptr;
}

Id copy(Id self, Sel)
{
    return send<Id, void*>(self, runtime().sel.copy_with_zone, nullptr);
}

Id mutable_copy(Id self, Sel)
{
    return send<Id, void*>(self, runtime().sel.mutable_copy_with_zone, nullptr);
}

Id perform(Id self, Sel, Sel selector)
{
    return send<Id>(self, selector);
}

Id perform_with_object(Id self, Sel, Sel selector, Id argument)
{
    return send<Id, Id>(self, selector, argument);
}

Id perform_with_objects(Id self, Sel, Sel selector, Id first, Id second)
{
    return send<Id, Id, Id>(self, selector, first, second);
}

Imp method_for_selector(Id self, Sel, Sel selector)
{
    return message_implementation(self->isa, selector);
}

} // namespace root

Runtime::Runtime()
{
    sel = {intern("alloc", false),
           intern("init", false),
           intern("retain", false),
           intern("release", false),
           intern("autorelease", false),
           intern("dealloc", false),
           intern("initialize", false),
           intern("load", false),
           intern("copyWithZone:", false),
           intern("mutableCopyWithZone:", false),
           intern(".cxx_construct", false),
           intern(".cxx_destruct", false),
           intern("isKindOfClass:", false),
           intern("respondsToSelector:", false),
           intern("new", false),
           intern("class", false)};
    const detail::MethodRecord instance_methods[] = {
        {"init", "@16@0:8", imp(&root::identity)},
        {"self", "@16@0:8", imp(&root::identity)},
        {"retain", "@16@0:8", imp(&root::retain)},
        {"release", "Vv16@0:8", imp(&root::release)},
        {"autorelease", "@16@0:8", imp(&root::autorelease)},
        {"retainCount", "Q16@0:8", imp(&root::retain_count)},
        {"dealloc", "v16@0:8", imp(&root::dealloc)},
        {"class", "#16@0:8", imp(&root::instance_class)},
        {"superclass", "#16@0:8", imp(&root::instance_superclass)},
        {"isKindOfClass:", "c24@0:8#16", imp(&root::is_kind_of_class)},
        {"isMemberOfClass:", "c24@0:8#16", imp(&root::is_member_of_class)},
        {"respondsToSelector:", "c24@0:8:16", imp(&root::responds_to_selector)},
        {"conformsToProtocol:", "c24@0:8@16", imp(&root::instance_conforms)},
        {"hash", "Q16@0:8", imp(&root::hash)},
        {"isEqual:", "c24@0:8@16", imp(&root::is_equal)},
        {"isProxy", "c16@0:8", imp(&root::no)},
        {"zone", "^{_NSZone=}16@0:8", imp(&root::zone)},
        {"copy", "@16@0:8", imp(&root::copy)},
        {"mutableCopy", "@16@0:8", imp(&root::mutable_copy)},
        {"performSelector:", "@24@0:8:16", imp(&root::perform)},
        {"performSelector:withObject:", "@32@0:8:16@24", imp(&root::perform_with_object)},
        {"performSelector:withObject:withObject:", "@40@0:8:16@24@32",
         imp(&root::perform_with_objects)},
        {"methodForSelector:", "^?24@0:8:16", imp(&root::method_for_selector)},
        {"finalize", "v16@0:8", imp(&root::nothing)},
    };
    const detail::MethodRecord class_methods[] = {
        {"alloc", "@16@0:8", imp(&root::alloc)},
        {"allocWithZone:", "@24@0:8^{_NSZone=}16", imp(&root::alloc_with_zone)},
        {"new", "@16@0:8", imp(&root::new_instance)},
        {"class", "#16@0:8", imp(&root::identity)},
        {"superclass", "#16@0:8", imp(&root::class_superclass)},
        {"load", "v16@0:8", imp(&root::nothing)},
        {"initialize", "v16@0:8", imp(&root::nothing)},
        {"retain", "@16@0:8", imp(&root::identity)},
        {"release", "Vv16@0:8", imp(&root::nothing)},
        {"autorelease", "@16@0:8", imp(&root::identity)},
        {"retainCount", "Q16@0:8", imp(&root::unlimited_retain_count)},
        {"isSubclassOfClass:", "c24@0:8#16", imp(&root::is_subclass_of_class)},
        {"instancesRespondToSelector:", "c24@0:8:16", imp(&root::instances_respond_to_selector)},
        {"conformsToProtocol:", "c24@0:8@16", imp(&root::class_conforms)},
    };
    const auto define = [&](ClassPair& pair, const char* name, Class superclass)
    {
        pair.cls.isa = &pair.meta;
        pair.cls.superclass = superclass;
        pair.meta.isa = &nsobject.meta;
        pair.meta.superclass = superclass ? superclass->isa : &pair.cls;
        return &install(&pair.cls, &pair.meta, name, sizeof(Object));
    };
    auto* const base = define(nsobject, "NSObject", nullptr);
    add(*base, instance_methods);
    add(*state_of(&nsobject.meta), class_methods);
    define(protocol, "Protocol", &nsobject.cls);
}

Runtime& runtime()
{
    // Guest objects can outlive static destruction, so this is never destroyed.
    static auto* const instance = new Runtime;
    return *instance;
}

std::vector<detail::MethodRecord> records(std::span<const MethodSpec> methods)
{
    std::vector<detail::MethodRecord> result;
    result.reserve(methods.size());
    for (const auto& method : methods)
    {
        result.push_back({method.selector, method.types, method.imp});
    }
    return result;
}

} // namespace

Sel sel_register(std::string_view name)
{
    auto& rt = runtime();
    const std::string terminated(name);
    const std::scoped_lock lock(rt.mutex);
    return rt.intern(terminated.c_str(), false);
}

Class define_class(ClassPair& storage, const char* name, Class superclass, std::size_t ivar_bytes,
                   std::span<const MethodSpec> instance_methods,
                   std::span<const MethodSpec> class_methods)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    if (storage.cls.cache[0] || rt.named_classes.contains(name) ||
        (superclass && !rt.classes.contains(superclass)))
    {
        fatal("cannot define class %s: duplicate name, reused storage or unknown superclass", name);
    }
    storage.cls.isa = &storage.meta;
    storage.cls.superclass = superclass;
    storage.meta.isa = superclass ? superclass->isa->isa : &storage.meta;
    storage.meta.superclass = superclass ? superclass->isa : &storage.cls;
    const auto start =
        superclass ? (state_of(superclass)->instance_size + 7) & ~std::size_t{7} : sizeof(Object);
    auto& state = rt.install(&storage.cls, &storage.meta, name, start + ivar_bytes);
    rt.add(state, records(instance_methods));
    rt.add(*state_of(&storage.meta), records(class_methods));
    return &storage.cls;
}

void add_methods(Class cls, std::span<const MethodSpec> instance_methods,
                 std::span<const MethodSpec> class_methods)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    rt.add(*state_of(cls), records(instance_methods));
    rt.add(*state_of(cls->isa), records(class_methods));
    rt.flush_caches();
}

Class nsobject_class()
{
    return &runtime().nsobject.cls;
}

Class lookup_class(std::string_view name)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    const auto found = rt.named_classes.find(std::string(name));
    return found == rt.named_classes.end() ? nullptr : found->second;
}

bool is_class(const void* pointer)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    return rt.classes.contains(static_cast<Class>(const_cast<void*>(pointer)));
}

const char* class_name(Class cls)
{
    return state_of(cls)->name.c_str();
}

std::size_t instance_size(Class cls)
{
    return state_of(cls)->instance_size;
}

std::size_t ivar_offset(Class superclass)
{
    return (state_of(superclass)->instance_size + 7) & ~std::size_t{7};
}

bool is_kind_of(Class cls, Class ancestor)
{
    for (Class current = cls; current; current = current->superclass)
    {
        if (current == ancestor)
        {
            return true;
        }
    }
    return false;
}

Imp method_implementation(Class cls, Sel selector)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    return rt.find(cls, selector);
}

Id create_instance(Class cls, std::size_t extra_bytes)
{
    auto& rt = runtime();
    std::vector<Imp> constructors;
    std::size_t size = 0;
    {
        const std::scoped_lock lock(rt.mutex);
        const auto* const state = state_of(cls);
        if (state->is_meta)
        {
            fatal("cannot instantiate metaclass %s", state->name.c_str());
        }
        size = std::max(state->instance_size, std::size_t{16}) + extra_bytes;
        for (Class current = cls; current; current = current->superclass)
        {
            const auto& methods = state_of(current)->methods;
            if (const auto method = methods.find(rt.sel.cxx_construct); method != methods.end())
            {
                constructors.push_back(method->second.imp);
            }
        }
    }
    auto* const object = static_cast<Id>(std::calloc(1, size));
    if (!object)
    {
        fatal("out of memory allocating an instance of %s", class_name(cls));
    }
    object->isa = cls;
    for (const auto constructor : constructors | std::views::reverse)
    {
        reinterpret_cast<Id (*)(Id, Sel)>(constructor)(object, rt.sel.cxx_construct);
    }
    return object;
}

Id retain(Id object)
{
    return object ? send<Id>(object, runtime().sel.retain) : nullptr;
}

void release(Id object)
{
    if (object)
    {
        send<void>(object, runtime().sel.release);
    }
}

Id autorelease(Id object)
{
    return object ? send<Id>(object, runtime().sel.autorelease) : nullptr;
}

void* pool_push()
{
    return reinterpret_cast<void*>(thread_pool.objects.size() + 1);
}

void pool_pop(void* token)
{
    const auto remaining = reinterpret_cast<std::uintptr_t>(token) - 1;
    if (!token || remaining > thread_pool.objects.size())
    {
        fatal("autorelease pool token is invalid or already popped");
    }
    thread_pool.drain(remaining);
}

namespace detail
{
struct Super
{
    Id receiver;
    Class cls;
};
} // namespace detail

extern "C"
{
    Imp logic_compat_objc_lookup_message(Id receiver, Sel selector)
    {
        return message_implementation(receiver->isa, selector);
    }

    // objc_msgSendSuper names the class to search; objc_msgSendSuper2 names
    // the class whose method is running.
    Imp logic_compat_objc_lookup_super(const detail::Super* super, Sel selector)
    {
        return message_implementation(super->cls, selector);
    }

    Imp logic_compat_objc_lookup_super2(const detail::Super* super, Sel selector)
    {
        if (!super->cls->superclass)
        {
            fatal("super send of %s from a root class", selector);
        }
        return message_implementation(super->cls->superclass, selector);
    }
}

namespace
{

// Entry points exported under their libobjc names.
namespace guest
{

Id retain_autoreleased_return_value(Id object)
{
    return retain(object);
}

Id retain_autorelease(Id object)
{
    return autorelease(retain(object));
}

Id unsafe_claim_autoreleased_return_value(Id object)
{
    return object;
}

void store_strong(Id* slot, Id replacement)
{
    const auto previous = *slot;
    if (previous != replacement)
    {
        // The previous object's dealloc can read or overwrite this slot.
        *slot = retain(replacement);
        release(previous);
    }
}

Id alloc(Class cls)
{
    return cls ? send<Id>(as_object(cls), runtime().sel.alloc) : nullptr;
}

Id alloc_init(Class cls)
{
    return cls ? send<Id>(alloc(cls), runtime().sel.init) : nullptr;
}

Id opt_new(Class cls)
{
    return cls ? send<Id>(as_object(cls), runtime().sel.new_instance) : nullptr;
}

Class opt_class(Id object)
{
    return object ? send<Class>(object, runtime().sel.class_object) : nullptr;
}

Id opt_self(Id object)
{
    return object;
}

Bool opt_is_kind_of_class(Id object, Class cls)
{
    return object && send<Bool, Class>(object, runtime().sel.is_kind_of_class, cls);
}

Bool opt_responds_to_selector(Id object, Sel selector)
{
    return object && send<Bool, Sel>(object, runtime().sel.responds_to_selector, selector);
}

Class get_class(const char* name)
{
    return name ? lookup_class(name) : nullptr;
}

Class get_meta_class(const char* name)
{
    const auto cls = get_class(name);
    return cls ? cls->isa : nullptr;
}

Class object_get_class(Id object)
{
    return object ? object->isa : nullptr;
}

const char* object_get_class_name(Id object)
{
    return object ? class_name(object->isa) : "nil";
}

const char* class_get_name(Class cls)
{
    return cls ? class_name(cls) : "nil";
}

Class class_get_superclass(Class cls)
{
    return cls ? cls->superclass : nullptr;
}

std::size_t class_get_instance_size(Class cls)
{
    return cls ? instance_size(cls) : 0;
}

Bool class_responds_to_selector(Class cls, Sel selector)
{
    return cls && selector && method_implementation(cls, selector) != nullptr;
}

Id class_create_instance(Class cls, std::size_t extra_bytes)
{
    return cls ? create_instance(cls, extra_bytes) : nullptr;
}

Id object_dispose(Id object)
{
    if (object)
    {
        dispose(object);
    }
    return nullptr;
}

Sel sel_register_name(const char* name)
{
    return name ? sel_register(name) : nullptr;
}

const char* sel_get_name(Sel selector)
{
    return selector ? selector : "<null selector>";
}

Id* property_slot(Id self, std::ptrdiff_t offset)
{
    return reinterpret_cast<Id*>(reinterpret_cast<char*>(self) + offset);
}

Id get_property(Id self, Sel, std::ptrdiff_t offset, Bool atomic)
{
    const auto slot = property_slot(self, offset);
    if (!atomic)
    {
        return *slot;
    }
    Id value = nullptr;
    {
        const std::scoped_lock lock(runtime().property_mutex);
        value = retain(*slot);
    }
    return autorelease(value);
}

void set_property(Id self, Sel, std::ptrdiff_t offset, Id value, Bool atomic, Bool should_copy)
{
    const auto slot = property_slot(self, offset);
    const auto replacement =
        should_copy ? send<Id, void*>(value, runtime().sel.copy_with_zone, nullptr) : retain(value);
    Id previous = nullptr;
    if (atomic)
    {
        const std::scoped_lock lock(runtime().property_mutex);
        previous = std::exchange(*slot, replacement);
    }
    else
    {
        previous = std::exchange(*slot, replacement);
    }
    release(previous);
}

void set_property_atomic(Id self, Sel selector, Id value, std::ptrdiff_t offset)
{
    set_property(self, selector, offset, value, true, false);
}

void set_property_nonatomic(Id self, Sel selector, Id value, std::ptrdiff_t offset)
{
    set_property(self, selector, offset, value, false, false);
}

void set_property_atomic_copy(Id self, Sel selector, Id value, std::ptrdiff_t offset)
{
    set_property(self, selector, offset, value, true, true);
}

void set_property_nonatomic_copy(Id self, Sel selector, Id value, std::ptrdiff_t offset)
{
    set_property(self, selector, offset, value, false, true);
}

void copy_struct(void* destination, const void* source, std::ptrdiff_t size, Bool atomic, Bool)
{
    if (atomic)
    {
        const std::scoped_lock lock(runtime().property_mutex);
        std::memmove(destination, source, static_cast<std::size_t>(size));
    }
    else
    {
        std::memmove(destination, source, static_cast<std::size_t>(size));
    }
}

} // namespace guest

template <typename Target> macho::HostSymbol symbol(std::string_view name, Target* target)
{
    return {name, reinterpret_cast<std::uintptr_t>(target), 0};
}

} // namespace

std::span<const macho::HostSymbol> libobjc_symbols()
{
    static const std::vector<macho::HostSymbol> symbols = []
    {
        auto& rt = runtime();
        const auto data = [](std::string_view name, const auto& object)
        {
            return macho::HostSymbol{name, reinterpret_cast<std::uintptr_t>(&object),
                                     sizeof(object)};
        };
        return std::vector<macho::HostSymbol>{
            data("_OBJC_CLASS_$_NSObject", rt.nsobject.cls),
            data("_OBJC_METACLASS_$_NSObject", rt.nsobject.meta),
            data("_OBJC_CLASS_$_Protocol", rt.protocol.cls),
            data("_OBJC_METACLASS_$_Protocol", rt.protocol.meta),
            data("__objc_empty_cache", empty_cache),
            symbol("_objc_msgSend", &logic_compat_objc_msgSend),
            symbol("_objc_msgSend_stret", &logic_compat_objc_msgSend_stret),
            symbol("_objc_msgSend_fpret", &logic_compat_objc_msgSend_fpret),
            symbol("_objc_msgSend_fp2ret", &logic_compat_objc_msgSend_fp2ret),
            symbol("_objc_msgSendSuper", &logic_compat_objc_msgSendSuper),
            symbol("_objc_msgSendSuper_stret", &logic_compat_objc_msgSendSuper_stret),
            symbol("_objc_msgSendSuper2", &logic_compat_objc_msgSendSuper2),
            symbol("_objc_msgSendSuper2_stret", &logic_compat_objc_msgSendSuper2_stret),
            symbol("_objc_retain", &retain),
            symbol("_objc_release", &release),
            symbol("_objc_autorelease", &autorelease),
            symbol("_objc_autoreleaseReturnValue", &autorelease),
            symbol("_objc_retainAutoreleasedReturnValue", &guest::retain_autoreleased_return_value),
            symbol("_objc_retainAutoreleaseReturnValue", &guest::retain_autorelease),
            symbol("_objc_retainAutorelease", &guest::retain_autorelease),
            symbol("_objc_unsafeClaimAutoreleasedReturnValue",
                   &guest::unsafe_claim_autoreleased_return_value),
            symbol("_objc_storeStrong", &guest::store_strong),
            symbol("_objc_autoreleasePoolPush", &pool_push),
            symbol("_objc_autoreleasePoolPop", &pool_pop),
            symbol("_objc_alloc", &guest::alloc),
            symbol("_objc_alloc_init", &guest::alloc_init),
            symbol("_objc_opt_new", &guest::opt_new),
            symbol("_objc_opt_class", &guest::opt_class),
            symbol("_objc_opt_self", &guest::opt_self),
            symbol("_objc_opt_isKindOfClass", &guest::opt_is_kind_of_class),
            symbol("_objc_opt_respondsToSelector", &guest::opt_responds_to_selector),
            symbol("_objc_getClass", &guest::get_class),
            symbol("_objc_lookUpClass", &guest::get_class),
            symbol("_objc_getMetaClass", &guest::get_meta_class),
            symbol("_object_getClass", &guest::object_get_class),
            symbol("_object_getClassName", &guest::object_get_class_name),
            symbol("_object_dispose", &guest::object_dispose),
            symbol("_class_getName", &guest::class_get_name),
            symbol("_class_getSuperclass", &guest::class_get_superclass),
            symbol("_class_getInstanceSize", &guest::class_get_instance_size),
            symbol("_class_respondsToSelector", &guest::class_responds_to_selector),
            symbol("_class_createInstance", &guest::class_create_instance),
            symbol("_sel_registerName", &guest::sel_register_name),
            symbol("_sel_getUid", &guest::sel_register_name),
            symbol("_sel_getName", &guest::sel_get_name),
            symbol("_objc_getProperty", &guest::get_property),
            symbol("_objc_setProperty", &guest::set_property),
            symbol("_objc_setProperty_atomic", &guest::set_property_atomic),
            symbol("_objc_setProperty_nonatomic", &guest::set_property_nonatomic),
            symbol("_objc_setProperty_atomic_copy", &guest::set_property_atomic_copy),
            symbol("_objc_setProperty_nonatomic_copy", &guest::set_property_nonatomic_copy),
            symbol("_objc_copyStruct", &guest::copy_struct),
        };
    }();
    return symbols;
}

namespace detail
{

std::expected<std::vector<LoadCall>, std::string> commit_image(const StagedImage& image)
{
    auto& rt = runtime();
    const std::scoped_lock lock(rt.mutex);
    std::unordered_map<Class, const StagedClass*> staged;
    std::unordered_map<std::string_view, const StagedClass*> staged_names;
    for (const auto& record : image.classes)
    {
        if (rt.named_classes.contains(std::string(record.name)) ||
            !staged_names.emplace(record.name, &record).second || rt.classes.contains(record.cls) ||
            rt.classes.contains(record.meta))
        {
            return std::unexpected("class " + std::string(record.name) + " is already registered");
        }
        const auto superclass = record.cls->superclass;
        if (superclass && !rt.classes.contains(superclass) && !staged.contains(superclass))
        {
            return std::unexpected("superclass of " + std::string(record.name) +
                                   " is not registered");
        }
        staged.emplace(record.cls, &record);
    }
    for (const auto& category : image.categories)
    {
        if (!rt.classes.contains(category.cls) && !staged.contains(category.cls))
        {
            return std::unexpected("a category extends a class that is not registered");
        }
    }
    for (const auto& reference : image.protocol_references)
    {
        const auto known = [&](const StagedProtocol& protocol)
        {
            return protocol.name == reference.second;
        };
        if (!rt.protocols.contains(std::string(reference.second)) &&
            std::ranges::none_of(image.protocols, known))
        {
            return std::unexpected("a protocol reference names an unknown protocol");
        }
    }

    for (const auto slot : image.selector_references)
    {
        *slot = rt.intern(*slot, true);
    }
    for (const auto& protocol : image.protocols)
    {
        const auto [entry, inserted] = rt.protocols.try_emplace(std::string(protocol.name),
                                                                ProtocolState{protocol.object, {}});
        if (inserted)
        {
            entry->second.inherited.assign(protocol.inherited.begin(), protocol.inherited.end());
            protocol.object->isa = &rt.protocol.cls;
        }
    }
    for (const auto& [slot, name] : image.protocol_references)
    {
        *slot = rt.protocols.find(std::string(name))->second.object;
    }
    std::vector<LoadCall> loads;
    const auto collect_load = [&](Class cls, std::span<const MethodRecord> class_methods)
    {
        const auto load =
            std::ranges::find_if(class_methods,
                                 [](const MethodRecord& method)
                                 {
                                     return std::string_view(method.selector) == "load";
                                 });
        if (load != class_methods.end())
        {
            loads.emplace_back(cls, load->imp);
        }
    };
    for (const auto& record : image.classes)
    {
        const auto superclass = record.cls->superclass;
        const std::size_t inherited_size = superclass ? state_of(superclass)->instance_size : 0;
        std::size_t slide = 0;
        if (record.instance_start < inherited_size)
        {
            // The superclass grew since this class was compiled: move the ivars.
            std::size_t alignment = 1;
            for (const auto& ivar : record.ivars)
            {
                alignment = std::max<std::size_t>(alignment, ivar.alignment);
            }
            slide = (inherited_size - record.instance_start + alignment - 1) & ~(alignment - 1);
            for (const auto& ivar : record.ivars)
            {
                *ivar.offset += static_cast<std::int32_t>(slide);
            }
        }
        auto& state =
            rt.install(record.cls, record.meta, record.name, record.instance_size + slide);
        rt.add(state, record.instance_methods);
        rt.add(*state_of(record.meta), record.class_methods);
        state.protocols.assign(record.protocols.begin(), record.protocols.end());
        collect_load(record.cls, record.class_methods);
    }
    for (const auto& category : image.categories)
    {
        auto& state = *state_of(category.cls);
        rt.add(state, category.instance_methods);
        rt.add(*state_of(category.cls->isa), category.class_methods);
        state.protocols.insert(state.protocols.end(), category.protocols.begin(),
                               category.protocols.end());
        collect_load(category.cls, category.class_methods);
    }
    rt.flush_caches();
    return loads;
}

} // namespace detail

} // namespace logic_compat::objc::darwin
