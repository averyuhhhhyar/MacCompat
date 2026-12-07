// SPDX-License-Identifier: GPL-3.0-or-later
// Runs an Intel macOS executable. Libraries outside the application come from
// the host-implemented system images.
#include <logic_compat/logging.hpp>
#include <logic_compat/runtime/bundle.hpp>
#include <logic_compat/runtime/launch.hpp>

#include <cstdlib>
#include <iostream>
#include <string_view>

int main(int argc, char** argv)
{
    const bool defer_missing = argc > 1 && std::string_view(argv[1]) == "--defer-missing-lazy";
    const int first = defer_missing ? 2 : 1;
    if (argc <= first || std::string_view(argv[first]) == "--help")
    {
        (argc <= first ? std::cerr : std::cout)
            << "Usage: " << argv[0] << " [--defer-missing-lazy] EXECUTABLE [ARG ...]\n";
        return argc <= first ? EXIT_FAILURE : EXIT_SUCCESS;
    }
    using namespace logic_compat;
    initialize_logging();
    std::error_code error;
    const auto executable = std::filesystem::canonical(argv[first], error);
    if (error)
    {
        log_error("cannot load {}: {}", argv[first], error.message());
        return EXIT_FAILURE;
    }
    // Dependencies outside the application must come from host images.
    const auto root = bundle_contents(executable).value_or(executable.parent_path());
    const auto bound =
        macho::bind_graph(executable, root, macho::AbsoluteInstallNames::under_provider_root,
                          runtime::host_images(),
                          defer_missing ? &runtime::missing_lazy_import_called : nullptr);
    if (!bound)
    {
        log_error("cannot load {}: {}", argv[first], bound.error().message);
        return EXIT_FAILURE;
    }
    if (const auto missing = bound->missing_lazy_imports(); !missing.empty())
    {
        log_warn("lazy imports without a provider: {}; calling one aborts the guest",
                 missing.size());
        for (const auto& import : missing)
        {
            log_debug("unresolved lazy import {} in {} (expected in {})", import.symbol,
                      import.importer, import.provider);
        }
    }
    const auto status = runtime::run_main(*bound, argc - first, argv + first);
    if (!status)
    {
        log_error("cannot start {}: {}", argv[first], status.error().message);
        std::exit(EXIT_FAILURE);
    }
    log_info("guest main returned {}", *status);
    // A worker can still release blocks or objects whose cleanup lives in the guest.
    // Keep its images mapped until the process exits.
    std::exit(*status);
}
