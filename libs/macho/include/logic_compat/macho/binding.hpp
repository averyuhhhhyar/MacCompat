// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <logic_compat/macho/dependencies.hpp>
#include <logic_compat/macho/mapping.hpp>
#include <logic_compat/types.hpp>

#include <span>
#include <string_view>

namespace logic_compat::macho
{

class BoundImage;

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

struct BoundClassImport
{
    usize image_index;
    u64 slot_offset;
    usize provider_index;
    std::string class_name;
    uptr target;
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

struct HostSymbol
{
    // Mach-O spelling, including the leading underscore of C symbols.
    std::string_view name;
    uptr address;
    // Bytes a bind addend may address. Zero permits only a zero addend.
    usize size = 0;
};

template <typename Function>
[[nodiscard]] HostSymbol host_function(std::string_view name, Function* target)
{
    return {name, reinterpret_cast<uptr>(target), 0};
}

// A dependency supplied by the embedding process instead of a Mach-O file.
// It satisfies a regular or weak load command whose path equals install_name
// when no file for that path exists under the dependency root. Names and
// symbol storage are borrowed for the duration of bind_graph; the addresses
// must stay valid while the bound images can run.
struct HostImage
{
    std::string_view install_name;
    std::span<const HostSymbol> symbols;
    // Consulted for a name that `symbols` does not list, for images backed by
    // a native library. Returns 0 for an unknown name. A resolved symbol has
    // no known size, so it accepts only a zero addend.
    uptr (*resolve)(std::string_view name, void* context) = nullptr;
    void* context = nullptr;
    // Accept the load command only. A deferred image has no exports or
    // resolver, and imports against it are rejected even when weak.
    bool deferred = false;
};

// A TAPI version 4 text stub (.tbd) naming every symbol of the image, so a
// Mach-O linker can link an x86_64 macOS image against it.
[[nodiscard]] std::string text_stub(const HostImage& image);

class BoundGraph
{
  public:
    BoundGraph(BoundGraph&&) noexcept = default;
    BoundGraph& operator=(BoundGraph&&) noexcept = default;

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
    // Snapshot of validated metadata at bind time, in dependency-first order.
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
    // Resolve a regular data export in the mapped image and bound the whole write.
    [[nodiscard]] std::expected<std::byte*, ParseError>
    writable_export(usize image_index, std::string_view name, usize width) const;

    // First export with this Mach-O spelling in graph discovery order. Zero
    // means absent. Includes regular mapped and explicitly supplied host exports.
    [[nodiscard]] auto find_export(std::string_view name) const -> std::expected<uptr, ParseError>;

  private:
    using HostExports = std::vector<std::pair<std::string, uptr>>;

    friend std::expected<BoundGraph, ParseError> bind_graph(const std::filesystem::path&,
                                                            const std::filesystem::path&,
                                                            AbsoluteInstallNames,
                                                            std::span<const HostImage>);
    BoundGraph(DependencyGraph graph, std::vector<MappedImage> mappings,
               std::vector<Inspection> inspections, InitializerPlan initializers,
               MainEntryPlan main_entry, std::vector<BoundClassImport> class_imports,
               std::vector<BoundObjcDataImport> objc_data_imports,
               std::vector<HostExports> host_exports) noexcept;

    DependencyGraph graph_;
    std::vector<MappedImage> mappings_;
    std::vector<Inspection> inspections_;
    InitializerPlan initializers_;
    MainEntryPlan main_entry_;
    std::vector<BoundClassImport> class_imports_;
    std::vector<BoundObjcDataImport> objc_data_imports_;
    std::vector<HostExports> host_exports_;
};

// Discovers and stages the supported acyclic graph. Mapping indices match graph
// image indices. Absolute dependency names can opt in to resolving under
// allowed_root with no host fallback. No guest code runs.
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
