// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/runtime/launch.hpp>

#include "host_images_internal.hpp"

#include <logic_compat/logging.hpp>
#include <logic_compat/objc/darwin.hpp>

#include <vector>

namespace logic_compat::runtime
{
namespace
{

struct ProgramVars;
using Entry = int (*)(int, char**, const char**, const char**);
using Initializer = void (*)(int, const char* const*, const char**, const char**,
                             const ProgramVars*);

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

} // namespace

std::expected<int, macho::ParseError> run_main(const macho::BoundGraph& bound, int argc,
                                               char** argv)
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
    const auto& graph = bound.graph();
    std::vector<bool> visited(graph.images.size());
    std::vector<std::size_t> order;
    append_dependencies_first(graph, 0, visited, order);

    prepare_guest_process(argc, argv);
    const auto pool = objc::darwin::pool_push();
    set_main_executable(graph.images.front().path);
    const char* empty[] = {nullptr};
    for (const auto index : order)
    {
        auto registered = objc::darwin::register_image(bound, index);
        if (!registered)
        {
            objc::darwin::pool_pop(pool);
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
                reinterpret_cast<Initializer>(target)(argc, argv, empty, empty, nullptr);
            }
        }
    }
    auto* const target = bound.mappings().front().host_base() + (*entry)->target_offset;
    log_info("starting {} at LC_MAIN", graph.images.front().path.string());
    const int status = reinterpret_cast<Entry>(target)(argc, argv, empty, empty);
    objc::darwin::pool_pop(pool);
    return status;
}

} // namespace logic_compat::runtime
