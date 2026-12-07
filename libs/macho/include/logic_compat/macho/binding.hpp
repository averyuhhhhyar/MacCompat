// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/dependencies.hpp>
#include <logic_compat/macho/host_image.hpp>
#include <logic_compat/macho/mapping.hpp>
#include <logic_compat/types.hpp>

#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace logic_compat::macho
{

class BoundImage;
namespace detail
{
class GraphBinder;
struct ImageQueries;
class MissingLazyTraps;
} // namespace detail

enum class InitializerKind
{
    function_pointer,
    image_offset
};

struct Initializer
{
    usize image_index;
    u64 target_offset;
    InitializerKind kind;
};

using InitializerPlan = std::expected<std::vector<Initializer>, ParseError>;

struct MainEntry
{
    u64 target_offset;
    u64 stack_size;
};

using MainEntryPlan = std::expected<std::optional<MainEntry>, ParseError>;

struct UnwindSections
{
    usize image_index;
    const std::byte* mach_header;
    std::span<const std::byte> compact_unwind;
    std::span<const std::byte> eh_frame;
};

struct BoundClassImport
{
    usize image_index;
    u64 slot_offset;
    usize provider_index;
    std::string class_name;
    uptr target;
};

struct ImageAddressInfo
{
    const char* path;
    const std::byte* header;
    const char* symbol;
    const std::byte* symbol_address;
};

enum class ObjcDataBindKind
{
    class_object,
    metaclass
};

struct BoundObjcDataImport
{
    usize image_index;
    u64 slot_offset;
    usize provider_index;
    std::string class_name;
    ObjcDataBindKind kind;
    uptr target;
};

// A strong import with no provider whose only slots are lazy symbol pointers
// (ChainedBind::lazy), so it can only be reached by calling it.
struct MissingLazyImport
{
    // Mach-O spelling.
    std::string symbol;
    // Graph path of the importing image.
    std::string importer;
    // Graph path of the image its library ordinal names; a host image's is its install name.
    std::string provider;
};

// Runs on the guest thread that called the import, with an aligned stack. It
// reports and must not return; the process is aborted if it does.
using MissingLazyHandler = void (*)(const MissingLazyImport&) noexcept;

// A TAPI version 4 text stub (.tbd) naming every symbol of the image, so a
// Mach-O linker can link an x86_64 macOS image against it.
[[nodiscard]] std::string text_stub(const HostImage& image);

// The Intel libSystem marker recognized by bind_graph in thread-local descriptors.
[[nodiscard]] auto intel_tlv_bootstrap_export() noexcept -> HostSymbol;

class BoundGraph
{
  public:
    BoundGraph(BoundGraph&&) noexcept;
    BoundGraph& operator=(BoundGraph&&) noexcept;
    ~BoundGraph();

    [[nodiscard]] const DependencyGraph& graph() const noexcept
    {
        return graph_;
    }
    [[nodiscard]] const std::vector<MappedImage>& mappings() const noexcept
    {
        return mappings_;
    }
    [[nodiscard]] const std::vector<Inspection>& inspections() const noexcept
    {
        return inspections_;
    }
    // Snapshot in depth-first completion order. An in-progress umbrella is not revisited.
    // Each target is relative to its mapping. A plan error does not invalidate
    // the mappings; no initializer is called by this API.
    [[nodiscard]] const InitializerPlan& initializers() const noexcept
    {
        return initializers_;
    }
    // A non-executable graph has no main entry. This metadata does not create
    // a guest stack or transfer control, and is independent of the initializer plan.
    [[nodiscard]] const MainEntryPlan& main_entry() const noexcept
    {
        return main_entry_;
    }
    // Bind-time snapshot of strong, zero-addend class imports in __objc_classrefs.
    [[nodiscard]] const std::vector<BoundClassImport>& class_imports() const noexcept
    {
        return class_imports_;
    }
    // Strong, zero-addend class/metaclass binds in __objc_data. slot_offset is
    // image-relative; target is the original bound host address. Before remapping,
    // validate the containing record, field, provider and current slot value.
    [[nodiscard]] const std::vector<BoundObjcDataImport>& objc_data_imports() const noexcept
    {
        return objc_data_imports_;
    }
    // Imports bound to an entry that reports to the graph's MissingLazyHandler.
    // The entries are unmapped with the graph.
    [[nodiscard]] auto missing_lazy_imports() const noexcept -> std::span<const MissingLazyImport>;
    // Resolve a regular data export in the mapped image and bound the whole write.
    [[nodiscard]] std::expected<std::byte*, ParseError>
    writable_export(usize image_index, std::string_view name, usize width) const;

    // First export with this Mach-O spelling in graph discovery order. Zero
    // means absent. Includes regular mapped and explicitly supplied host exports.
    [[nodiscard]] auto find_export(std::string_view name) const -> std::expected<uptr, ParseError>;

    // Ordinary Intel dyld2 handle: search the root, then each image's direct
    // dependencies before descending by branch in load-command order. Whole-library
    // reexports are visited as dependencies. Zero means absent.
    [[nodiscard]] auto find_export(usize root_image, std::string_view name) const
        -> std::expected<uptr, ParseError>;

    // Finds the image containing a host instruction address in file-backed
    // executable bytes. The caller adjusts return addresses if appropriate.
    // Empty spans mean absent sections. Section contents are not decoded.
    // The result borrows the graph's mappings with their initial permissions.
    [[nodiscard]] auto find_unwind_sections(uptr pc) const
        -> std::expected<std::optional<UnwindSections>, ParseError>;

    // Results borrow validated guest mappings and immutable graph data.
    [[nodiscard]] const std::byte* image_header(usize image_index) const noexcept;
    [[nodiscard]] auto section_data(const void* header, std::string_view segment,
                                    std::string_view section) const noexcept
        -> std::optional<std::span<std::byte>>;
    [[nodiscard]] auto address_info(const void* address) const noexcept
        -> std::optional<ImageAddressInfo>;

  private:
    using HostExports = std::vector<std::pair<std::string, uptr>>;

    auto find_direct_export(usize index, std::string_view name) const
        -> std::expected<uptr, ParseError>;

    friend class detail::GraphBinder;
    BoundGraph(DependencyGraph graph, std::vector<MappedImage> mappings,
               std::vector<Inspection> inspections, InitializerPlan initializers,
               MainEntryPlan main_entry, std::vector<BoundClassImport> class_imports,
               std::vector<BoundObjcDataImport> objc_data_imports,
               std::vector<HostExports> host_exports, std::vector<detail::ImageQueries> queries,
               std::unique_ptr<detail::MissingLazyTraps> lazy_traps) noexcept;

    DependencyGraph graph_;
    std::vector<MappedImage> mappings_;
    std::vector<Inspection> inspections_;
    InitializerPlan initializers_;
    MainEntryPlan main_entry_;
    std::vector<BoundClassImport> class_imports_;
    std::vector<BoundObjcDataImport> objc_data_imports_;
    std::vector<HostExports> host_exports_;
    std::vector<detail::ImageQueries> queries_;
    std::unique_ptr<detail::MissingLazyTraps> lazy_traps_;
};

// Discovers and stages the supported dependency graph. Mapping indices match graph
// image indices. Absolute dependency names can opt in to resolving under
// allowed_root with no host fallback. A changed discovery input is rejected
// when revalidated for staging. Uses the same host requirements as dependency
// discovery. Image-local Intel TLS is prepared before publication; TLS pointers
// remain valid only for their originating thread and while the graph is live.
// No guest code runs.
[[nodiscard]] std::expected<BoundGraph, ParseError>
bind_graph(const std::filesystem::path& entry, const std::filesystem::path& allowed_root);
[[nodiscard]] std::expected<BoundGraph, ParseError>
bind_graph(const std::filesystem::path& entry, const std::filesystem::path& allowed_root,
           AbsoluteInstallNames absolute_names);
// Host images have an empty mapping and inspection at their graph index, no
// dependencies and no initializers. Duplicate install names are rejected.
[[nodiscard]] std::expected<BoundGraph, ParseError>
bind_graph(const std::filesystem::path& entry, const std::filesystem::path& allowed_root,
           AbsoluteInstallNames absolute_names, std::span<const HostImage> host_images);
// As above, but a MissingLazyImport does not fail the bind: its slots are bound
// to an entry that calls on_missing_call and never returns to the guest. Imports
// with any other slot or an addend, imports from an absent or deferred library
// and chained-fixup images stay strict. More than 16384 such imports fail the bind.
[[nodiscard]] std::expected<BoundGraph, ParseError>
bind_graph(const std::filesystem::path& entry, const std::filesystem::path& allowed_root,
           AbsoluteInstallNames absolute_names, std::span<const HostImage> host_images,
           MissingLazyHandler on_missing_call);

class MappedProvider
{
  public:
    MappedProvider(MappedProvider&&) noexcept = default;

  private:
    friend std::expected<MappedProvider, ParseError> map_provider(const std::vector<std::byte>&);
    friend std::expected<BoundImage, ParseError> bind_image(const std::vector<std::byte>&,
                                                            MappedProvider&&);
    MappedProvider(MappedImage mapping, Inspection inspection, std::vector<std::byte> trie);

    MappedImage mapping_;
    Inspection inspection_;
    std::vector<std::byte> trie_;
};

class BoundImage
{
  public:
    BoundImage(BoundImage&&) noexcept = default;
    BoundImage& operator=(BoundImage&&) noexcept = default;

    [[nodiscard]] const MappedImage& consumer() const noexcept
    {
        return consumer_;
    }
    [[nodiscard]] const MappedImage& provider() const noexcept
    {
        return provider_;
    }

  private:
    friend std::expected<BoundImage, ParseError> bind_image(const std::vector<std::byte>&,
                                                            MappedProvider&&);
    BoundImage(MappedImage provider, MappedImage consumer) noexcept;

    MappedImage provider_;
    MappedImage consumer_;
};

// Maps a dependency-free chained-fixup dylib with a modern export trie.
[[nodiscard]] std::expected<MappedProvider, ParseError>
map_provider(const std::vector<std::byte>& bytes);

// Stages a dylib with one explicit dependency. Takes ownership of the provider
// only on success. Never executes either image.
[[nodiscard]] std::expected<BoundImage, ParseError> bind_image(const std::vector<std::byte>& bytes,
                                                               MappedProvider&& provider);

} // namespace logic_compat::macho
