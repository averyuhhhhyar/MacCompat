// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/appkit/application.hpp>
#include <logic_compat/appkit/window.hpp>
#include <logic_compat/darwin/process.hpp>
#include <logic_compat/logging.hpp>
#include <logic_compat/macho/binding.hpp>
#include <logic_compat/objc/image.hpp>
#include <logic_compat/platform.hpp>
#include <logic_compat/runtime/coregraphics_provider.h>
#include <logic_compat/runtime/launch.hpp>
#include <logic_compat/runtime/objc_ownership_provider.h>
#include <logic_compat/runtime/objc_pool_provider.h>
#include <logic_compat/runtime/objc_provider.h>
#include <logic_compat/runtime/objc_weak_provider.h>

#include <logic_compat/runtime/bundle.hpp>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <span>

namespace
{

using logic_compat::macho::BoundGraph;

int bundle_application_main(int argc, const char** argv)
{
    const int status = logic_compat::appkit::Application::application_main(argc, argv);
    logic_compat::log_info("NSApplicationMain exiting with status {}", status);
    std::exit(status);
}
struct ProgramVars;

bool install(const BoundGraph& bound, std::size_t index, std::string_view name, const auto& value,
             bool optional = false)
{
    const auto bytes = std::as_bytes(std::span(&value, 1));
    const auto slot = bound.writable_export(index, name, bytes.size());
    if (!slot)
    {
        if (optional && slot.error().code == logic_compat::macho::ErrorCode::unresolved_symbol)
        {
            return true;
        }
        logic_compat::log_error("provider {}: {}", bound.graph().images[index].path.string(),
                                slot.error().message);
        return false;
    }
    std::memcpy(*slot, bytes.data(), bytes.size());
    return true;
}

int launch(const char* root, int argc, char** argv)
{
    using namespace logic_compat;
    const auto bound = macho::bind_graph(
        argv[0], root, macho::AbsoluteInstallNames::under_provider_root, runtime::host_images());
    if (!bound)
    {
        log_error("cannot load {}: {}", argv[0], bound.error().message);
        return EXIT_FAILURE;
    }
    // A graph that uses any host-implemented system image runs on the
    // Darwin-layout runtime. Fixture roots supply every system image as a file.
    if (std::ranges::any_of(bound->graph().images, &macho::DependencyImage::host_provided))
    {
        const auto status = runtime::run_main(*bound, argc, argv);
        if (!status)
        {
            log_error("cannot start {}: {}", argv[0], status.error().message);
            return EXIT_FAILURE;
        }
        log_info("guest main returned {}", *status);
        return *status;
    }
    const auto& entry = bound->main_entry();
    if (!entry || !*entry || (*entry)->stack_size != 0)
    {
        log_error("expected an Intel executable with a validated LC_MAIN and default stack size");
        return EXIT_FAILURE;
    }
    const auto& initializers = bound->initializers();
    if (!initializers)
    {
        log_error("invalid initializer plan: {}", initializers.error().message);
        return EXIT_FAILURE;
    }
    const auto& images = bound->graph().images;
    const auto& edges = images.front().dependencies;
    const auto provider = [&](std::string_view name) -> std::optional<std::size_t>
    {
        const auto edge = std::ranges::find(edges, name, &macho::DependencyEdge::load_path);
        if (edge == edges.end() || edge->weak || !images[edge->image_index].dependencies.empty())
        {
            return std::nullopt;
        }
        return edge->image_index;
    };
    const auto appkit = provider("/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit");
    const auto graphics =
        provider("/System/Library/Frameworks/CoreGraphics.framework/Versions/A/CoreGraphics");
    const auto objc = provider("/usr/lib/libobjc.A.dylib");
    const auto libsystem = provider("/usr/lib/libSystem.B.dylib");
    const std::size_t provider_count = libsystem ? 4 : 3;
    if (images.size() != provider_count + 1 || edges.size() != provider_count || !appkit ||
        !graphics || !objc)
    {
        log_error("unsupported graph: expected direct AppKit, CoreGraphics and libobjc "
                  "compatibility providers, optionally libSystem.B.dylib");
        return EXIT_FAILURE;
    }
    const auto principal = bundle_principal_class(images.front().path);
    if (!principal)
    {
        log_error("bundle metadata: {}", principal.error());
        return EXIT_FAILURE;
    }
    appkit::Window window;
    std::optional<appkit::Application> application;
    if (*principal)
    {
        application.emplace(window, **principal);
    }
    else
    {
        application.emplace(window);
    }
    if (!application->registered())
    {
        log_error("could not register AppKit runtime classes");
        return EXIT_FAILURE;
    }
    constexpr MaccompatCoreGraphicsBridge coregraphics{CGContextSetRGBFillColor, CGContextFillRect};
    if (!install(*bound, *objc, "_maccompat_fixture_host_objc", objc_provider) ||
        !install(*bound, *objc, "_maccompat_host_objc_pool", objc_pool_provider, true) ||
        !install(*bound, *objc, "_maccompat_host_objc_ownership", objc_ownership_provider, true) ||
        !install(*bound, *objc, "_maccompat_host_objc_weak", objc_weak_provider, true) ||
        !install(*bound, *objc, "_maccompat_host_move_weak", &logic_compat_objc_move_weak, true) ||
        !install(*bound, *graphics, "_maccompat_host_coregraphics", coregraphics) ||
        !install(*bound, *graphics, "_maccompat_host_graphics_state", graphics_state_provider,
                 true) ||
        !install(*bound, *graphics, "_maccompat_host_clip_to_rect", &CGContextClipToRect, true) ||
        !install(*bound, *graphics, "_maccompat_host_translate_ctm", &CGContextTranslateCTM,
                 true) ||
        !install(*bound, *graphics, "_maccompat_host_scale_ctm", &CGContextScaleCTM, true) ||
        (libsystem && !install(*bound, *libsystem, "_maccompat_fixture_host_getpid",
                               &logic_compat_darwin_getpid)))
    {
        return EXIT_FAILURE;
    }
    const bool uses_super = std::ranges::any_of(
        bound->inspections().front().segments,
        [](const macho::Segment& segment)
        {
            return std::ranges::any_of(segment.sections,
                                       [](const macho::Section& section)
                                       {
                                           return section.name == "__objc_superrefs" &&
                                                  section.size != 0;
                                       });
        });
    if (uses_super && !install(*bound, *objc, "_maccompat_host_lookup_super",
                               &logic_compat_objc_lookup_super_imp))
    {
        return EXIT_FAILURE;
    }
    if (*principal)
    {
        const auto slot = bound->writable_export(*appkit, "_NSApp", sizeof(MaccompatObject));
        if (!slot || reinterpret_cast<std::uintptr_t>(*slot) % alignof(MaccompatObject) != 0)
        {
            log_error("invalid NSApp publication slot");
            return EXIT_FAILURE;
        }
        application->bind_nsapp_slot(reinterpret_cast<MaccompatObject*>(*slot));
        if (!install(*bound, *appkit, "_maccompat_host_application_main", &bundle_application_main))
        {
            return EXIT_FAILURE;
        }
        log_info("bundle principal class: {}", **principal);
    }
    else if (!install(*bound, *appkit, "_NSApp", application->receiver()))
    {
        return EXIT_FAILURE;
    }
    using objc::ImportedClass;
    const std::array imported{ImportedClass{*appkit, "NSApplication"},
                              ImportedClass{*appkit, "NSWindow"}, ImportedClass{*appkit, "NSView"}};
    const auto classes = objc::register_image_classes(*bound, 0, imported);
    if (!classes)
    {
        log_error("Objective-C registration failed: {}", classes.error().message);
        return EXIT_FAILURE;
    }
    using Entry = int (*)(int, char**, const char**, const char**);
    using Initializer =
        void (*)(int, const char* const*, const char**, const char**, const ProgramVars*);
    const char* empty[] = {nullptr};
    for (const auto& initializer : *initializers)
    {
        auto* const target =
            bound->mappings()[initializer.image_index].host_base() + initializer.target_offset;
        reinterpret_cast<Initializer>(target)(argc, argv, empty, empty, nullptr);
    }
    auto* const target = bound->mappings().front().host_base() + (*entry)->target_offset;
    log_info("starting {} at LC_MAIN", argv[0]);
    const int status = reinterpret_cast<Entry>(target)(argc, argv, empty, empty);
    objc::dispose_image_classes(*classes);
    log_info("guest main returned {}", status);
    return status;
}

void usage(std::ostream& out)
{
    out << "Usage: macho-run --root COMPATIBILITY_ROOT EXECUTABLE [ARG ...]\n";
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--help")
    {
        usage(std::cout);
        return EXIT_SUCCESS;
    }
    if (argc < 4 || std::string_view(argv[1]) != "--root" || !*argv[2] || !*argv[3])
    {
        usage(std::cerr);
        return EXIT_FAILURE;
    }
    logic_compat::initialize_logging();
    if constexpr (logic_compat::host_os_name() != "Linux" ||
                  logic_compat::host_architecture_name() != "x86_64")
    {
        logic_compat::log_error("guest execution requires an x86_64 Linux host");
        return EXIT_FAILURE;
    }
    return launch(argv[2], argc - 3, argv + 3);
}
