// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include "exit_handlers.hpp"
#include "guest_mappings.hpp"
#include "host_images_internal.hpp"
#include "image_queries.hpp"
#include "process_vars.hpp"
#include "pthread_keys.hpp"

#include <logic_compat/darwin/numeric_locale.hpp>
#include <logic_compat/logging.hpp>
#include <logic_compat/objc/darwin.hpp>
#include <logic_compat/objc/exception_frames.hpp>
#include <logic_compat/objc/image_notifications.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <string_view>
#include <vector>

namespace logic_compat::runtime
{
namespace
{

using Entry = int (*)(int, char**, char**, char**);
using Initializer = void (*)(int, const char* const*, const char* const*, const char* const*,
                             const ProgramVars*);

class ExportScope;
std::mutex export_scope_mutex;
ExportScope* active_scope = nullptr;
u64 export_epoch = 0;
// Keep small sentinels and Darwin's negative magic handles out of the token range.
// Tokens are never dereferenced or reissued, even after a close or relaunch.
uptr last_handle_token = 0xffff;

struct DlError
{
    u64 epoch;
    bool pending;
    std::array<char, 256> message;
};
thread_local DlError dl_error{};

void* dl_failure(std::string_view message) noexcept
{
    const auto size = message.copy(dl_error.message.data(), dl_error.message.size() - 1);
    dl_error.message[size] = '\0';
    dl_error.epoch = export_epoch;
    dl_error.pending = true;
    return nullptr;
}

class AutoreleasePool
{
  public:
    AutoreleasePool() = default;
    AutoreleasePool(const AutoreleasePool&) = delete;
    AutoreleasePool& operator=(const AutoreleasePool&) = delete;

    ~AutoreleasePool()
    {
        exit_handlers_.stop_worker_admission();
        for (;;)
        {
            exit_handlers_.drain_before_pool_pop();
            objc::darwin::pool_pop(token_);
            if (exit_handlers_.close_if_idle())
            {
                return;
            }
            // A guest -dealloc registered another handler. Its autoreleases need a pool too.
            token_ = objc::darwin::pool_push();
        }
    }

  private:
    GuestThreadKeys thread_keys_;
    GuestExitScope exit_handlers_;
    void* token_ = objc::darwin::pool_push();
};

class ExportScope
{
  public:
    explicit ExportScope(const macho::BoundGraph& bound)
        : graph(bound), handles_(bound.graph().images.size())
    {
        const auto& images = graph.graph().images;
        for (usize i = 0; i < images.size(); ++i)
        {
            add_identity(images[i].path.native(), i);
            for (const auto& dylib : graph.inspections()[i].dynamic_libraries)
            {
                if (dylib.kind == "id")
                {
                    add_identity(dylib.path, i);
                }
            }
            for (const auto& edge : images[i].dependencies)
            {
                if (edge.image_index)
                {
                    add_identity(edge.load_path, *edge.image_index);
                }
            }
        }
        const std::scoped_lock lock(export_scope_mutex);
        if (!active_scope)
        {
            ++export_epoch;
            active_scope = this;
            active_ = true;
        }
    }

    ~ExportScope()
    {
        if (active_)
        {
            const std::scoped_lock lock(export_scope_mutex);
            active_scope = nullptr;
            ++export_epoch;
        }
    }

    ExportScope(const ExportScope&) = delete;
    ExportScope& operator=(const ExportScope&) = delete;

    [[nodiscard]] bool active() const noexcept
    {
        return active_;
    }

    void* open(std::string_view path) noexcept
    {
        const auto found = identities_.find(path);
        if (found == identities_.end())
        {
            if (!path.starts_with('/') && !path.starts_with("@loader_path/") &&
                !path.starts_with("@executable_path/") && !path.starts_with("@rpath/"))
            {
                return dl_failure(
                    "dlopen path search is unsupported: expected an exact loaded image identity");
            }
            return dl_failure("image not already loaded");
        }
        if (!found->second)
        {
            return dl_failure("ambiguous loaded image identity");
        }
        auto& handle = handles_[*found->second];
        if (!handle.token)
        {
            if (last_handle_token == static_cast<uptr>(std::numeric_limits<iptr>::max()))
            {
                return dl_failure("dlopen handle tokens exhausted");
            }
            handle.token = reinterpret_cast<void*>(++last_handle_token);
        }
        if (handle.references == std::numeric_limits<usize>::max())
        {
            return dl_failure("dlopen reference count exhausted");
        }
        ++handle.references;
        return handle.token;
    }

    auto image_for(void* token) const noexcept -> std::optional<usize>
    {
        if (token)
        {
            const auto found = std::ranges::find(handles_, token, &Handle::token);
            if (found != handles_.end())
            {
                return static_cast<usize>(found - handles_.begin());
            }
        }
        return std::nullopt;
    }

    void release(usize index) noexcept
    {
        auto& handle = handles_[index];
        if (--handle.references == 0)
        {
            handle.token = nullptr;
        }
    }

    const macho::BoundGraph& graph;

  private:
    void add_identity(std::string_view name, usize index)
    {
        const auto [it, inserted] = identities_.try_emplace(name, index);
        if (!inserted && it->second != index)
        {
            it->second.reset();
        }
    }

    struct Handle
    {
        void* token = nullptr;
        usize references = 0;
    };
    // Keys borrow the immutable bound graph. A disputed spelling has no target.
    std::map<std::string_view, std::optional<usize>> identities_;
    std::vector<Handle> handles_;
    bool active_ = false;
};

void append_dependencies_first(const macho::DependencyGraph& graph, std::size_t index,
                               std::vector<bool>& visited, std::vector<std::size_t>& order)
{
    if (visited[index])
    {
        return;
    }
    visited[index] = true;
    for (const auto& edge : graph.images[index].dependencies)
    {
        if (edge.image_index)
        {
            append_dependencies_first(graph, *edge.image_index, visited, order);
        }
    }
    if (!graph.images[index].host_provided)
    {
        order.push_back(index);
    }
}

bool exports_host_libsystem(const macho::DependencyGraph& graph, usize index,
                            std::vector<std::optional<bool>>& known)
{
    if (!known[index])
    {
        const auto& image = graph.images[index];
        // Dependency discovery has already bounded the depth and excluded cycles.
        known[index] = image.host_provided
                           ? image.path == "/usr/lib/libSystem.B.dylib"
                           : std::ranges::any_of(image.dependencies,
                                                 [&](const auto& edge)
                                                 {
                                                     return edge.reexport && edge.image_index &&
                                                            exports_host_libsystem(
                                                                graph, *edge.image_index, known);
                                                 });
    }
    return *known[index];
}

} // namespace

std::byte* guest_getsectiondata(const void* header, const char* segment, const char* section,
                                u64* size) noexcept
{
    const std::scoped_lock lock(export_scope_mutex);
    return active_scope ? query_section(active_scope->graph, header, segment, section, size)
                        : nullptr;
}

int guest_dladdr(const void* address, macho::ImageAddressInfo* info) noexcept
{
    const std::scoped_lock lock(export_scope_mutex);
    return active_scope ? query_address(active_scope->graph, address, info) : 0;
}

void* guest_dlopen(const char* path, int mode) noexcept
{
    constexpr int darwin_rtld_lazy = 0x01;
    constexpr int darwin_rtld_noload = 0x10;
    const std::scoped_lock lock(export_scope_mutex);
    dl_error.pending = false;
    if (mode != darwin_rtld_noload && mode != (darwin_rtld_noload | darwin_rtld_lazy))
    {
        return dl_failure("unsupported dlopen mode: expected RTLD_NOLOAD with optional RTLD_LAZY");
    }
    if (!path)
    {
        return dl_failure("dlopen with a null path is unsupported");
    }
    constexpr usize path_capacity = 4096;
    const auto length = ::strnlen(path, path_capacity);
    if (length == 0 || length == path_capacity)
    {
        return dl_failure("empty or oversized dlopen path");
    }
    if (!active_scope)
    {
        return dl_failure("no active guest launch");
    }
    return active_scope->open({path, length});
}

int guest_dlclose(void* handle) noexcept
{
    const std::scoped_lock lock(export_scope_mutex);
    dl_error.pending = false;
    if (active_scope)
    {
        if (const auto index = active_scope->image_for(handle))
        {
            active_scope->release(*index);
            return 0;
        }
    }
    dl_failure("invalid handle passed to dlclose()");
    return -1;
}

char* guest_dlerror() noexcept
{
    const std::scoped_lock lock(export_scope_mutex);
    if (dl_error.pending && dl_error.epoch == export_epoch)
    {
        dl_error.pending = false;
        return dl_error.message.data();
    }
    return nullptr;
}

void* guest_dlsym(void* handle, const char* symbol) noexcept
{
    constexpr iptr darwin_rtld_default = -2;
    const std::scoped_lock lock(export_scope_mutex);
    dl_error.pending = false;
    if (!active_scope)
    {
        return dl_failure("no active guest launch");
    }
    std::array<char, 4096> macho_name;
    const auto length = symbol ? ::strnlen(symbol, macho_name.size()) : 0;
    if (length == 0 || length == macho_name.size())
    {
        return dl_failure("empty or oversized dlsym symbol name");
    }
    macho_name[0] = '_';
    std::memcpy(macho_name.data() + 1, symbol, length);
    const std::string_view name(macho_name.data(), length + 1);
    std::optional<usize> index;
    if (reinterpret_cast<iptr>(handle) != darwin_rtld_default)
    {
        if (reinterpret_cast<iptr>(handle) <= 0)
        {
            return dl_failure("unsupported dlsym search handle");
        }
        index = active_scope->image_for(handle);
        if (!index)
        {
            return dl_failure("invalid handle passed to dlsym()");
        }
    }
    try
    {
        const auto& graph = active_scope->graph;
        const auto address = index ? graph.find_export(*index, name) : graph.find_export(name);
        if (!address)
        {
            return dl_failure(address.error().message);
        }
        return *address ? reinterpret_cast<void*>(*address) : dl_failure("symbol not found");
    }
    catch (...)
    {
        return dl_failure("guest export lookup failed");
    }
}

void missing_lazy_import_called(const macho::MissingLazyImport& import) noexcept
{
    log_critical("missing symbol called: {} (referenced from {}, expected in {})", import.symbol,
                 import.importer, import.provider);
    std::abort();
}

auto run_main(const macho::BoundGraph& bound, int argc, char** argv)
    -> std::expected<int, macho::ParseError>
{
    const auto& entry = bound.main_entry();
    const auto& initializers = bound.initializers();
    if (!initializers)
    {
        return std::unexpected(initializers.error());
    }
    if (!entry)
    {
        return std::unexpected(entry.error());
    }
    if (!*entry || (*entry)->stack_size != 0)
    {
        return std::unexpected(
            macho::ParseError{macho::ErrorCode::unsupported_entry_point, 0,
                              "expected an executable with LC_MAIN and the default stack size"});
    }
    if (argc < 1 || !argv)
    {
        return std::unexpected(macho::ParseError{macho::ErrorCode::unsupported_entry_point, 0,
                                                 "expected a guest argument vector with argv[0]"});
    }
    const std::span arguments(argv, static_cast<usize>(argc));
    if (std::ranges::contains(arguments, nullptr))
    {
        return std::unexpected(macho::ParseError{macho::ErrorCode::unsupported_entry_point, 0,
                                                 "null guest argument before argc"});
    }
    const auto* header = bound.image_header(0);
    if (!header)
    {
        return std::unexpected(macho::ParseError{
            macho::ErrorCode::malformed, 0, "missing mapped executable header or load commands"});
    }
    const auto& graph = bound.graph();
    if (const auto missing = bound.missing_lazy_imports();
        !missing.empty() && !GuestThreadKeys::identity_available())
    {
        std::vector<std::optional<bool>> known(graph.images.size());
        for (const auto& import : missing)
        {
            if (import.symbol != "_pthread_self" && import.symbol != "_pthread_mach_thread_np" &&
                import.symbol != "_pthread_from_mach_thread_np")
            {
                continue;
            }
            const auto provider =
                std::ranges::find_if(graph.images,
                                     [&](const auto& image)
                                     {
                                         return image.path.native() == import.provider;
                                     });
            if (provider != graph.images.end() &&
                exports_host_libsystem(graph, provider - graph.images.begin(), known))
            {
                return std::unexpected(macho::ParseError{
                    macho::ErrorCode::unsupported_binding, 0,
                    import.importer + ": " + import.symbol + " from " + import.provider +
                        " requires host libSystem pthread identity (PR_GET_TID_ADDRESS "
                        "unavailable)"});
            }
        }
    }
    std::vector<bool> visited(graph.images.size());
    std::vector<std::size_t> order;
    append_dependencies_first(graph, 0, visited, order);

    const ExportScope export_scope(bound);
    if (!export_scope.active())
    {
        return std::unexpected(macho::ParseError{macho::ErrorCode::unsupported_entry_point, 0,
                                                 "another guest is already running"});
    }
    const GuestMappings mappings(bound);
    objc::darwin::ExceptionFrames frames;
    if (const auto installed = frames.install(bound); !installed)
    {
        if (installed.error().code != macho::ErrorCode::unsupported_unwind)
        {
            return std::unexpected(installed.error());
        }
        log_warn("guest exception frames unavailable: {}", installed.error().message);
    }
    const darwin::NumericLocaleScope numeric_locales;
    GuestProcessVars process(header, graph.images.front().path, arguments);
    prepare_guest_process(argc, process.argv);
    const objc::darwin::ImageNotificationScope image_notifications(bound);
    const AutoreleasePool pool;
    set_main_executable(graph.images.front().path);
    for (const auto index : order)
    {
        auto registered = objc::darwin::register_image(bound, index);
        if (!registered)
        {
            registered.error().message =
                graph.images[index].path.string() + ": " + registered.error().message;
            return std::unexpected(std::move(registered.error()));
        }
        if (registered->classes + registered->categories + registered->protocols != 0)
        {
            log_info("Objective-C: registered {} classes, {} categories and {} protocols from {}",
                     registered->classes, registered->categories, registered->protocols,
                     graph.images[index].path.filename().string());
        }
        for (const auto& initializer : *initializers)
        {
            if (initializer.image_index == index)
            {
                auto* const target =
                    bound.mappings()[index].host_base() + initializer.target_offset;
                reinterpret_cast<Initializer>(target)(argc, process.argv, process.envp,
                                                      process.apple, &process.variables);
            }
        }
    }
    auto* const target = bound.mappings().front().host_base() + (*entry)->target_offset;
    log_info("starting {} at LC_MAIN", graph.images.front().path.string());
    return reinterpret_cast<Entry>(target)(argc, process.argv, process.envp, process.apple);
}

} // namespace logic_compat::runtime
