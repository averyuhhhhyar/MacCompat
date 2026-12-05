// SPDX-License-Identifier: GPL-3.0-or-later
#include <logic_compat/darwin/io.hpp>
#include <logic_compat/darwin/process.hpp>
#include <logic_compat/macho/binding.hpp>
#include <logic_compat/objc/image.hpp>
#include <logic_compat/runtime/objc_ownership_provider.h>
#include <logic_compat/runtime/objc_pool_provider.h>
#include <logic_compat/runtime/objc_provider.h>
#include <logic_compat/runtime/objc_weak_provider.h>

#include "../fixtures/macho_cfstring_fixture.h"
#include "../fixtures/macho_objc_fixture.h"
#include "../fixtures/macho_run_loop_fixture.h"
#include "../fixtures/macho_write_fixture.h"

#ifdef LOGIC_TEST_WINDOW_FIXTURE
#include <logic_compat/appkit/application.hpp>
#include <logic_compat/appkit/window.hpp>

#include "../fixtures/macho_nswindow_fixture.h"
#include "../fixtures/macho_window_fixture.h"
#include "sdl_window_fixture.hpp"
#include <logic_compat/runtime/coregraphics_provider.h>
#include <optional>
#endif

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string_view>

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

struct MaccompatFixtureProgramVars;

#if !defined(__linux__) || !defined(__x86_64__)
#error "The initializer fixture requires x86_64 Linux"
#endif

namespace
{

using logic_compat::macho::BoundGraph;
using logic_compat::macho::ErrorCode;

struct FixtureImage
{
    std::size_t index;
    std::string_view filename;
    std::string_view initializer;
    std::string_view sentinel;
};

constexpr std::array fixtures{
    FixtureImage{1, "graph_tail.dylib", "_maccompat_tail_init", "_maccompat_graph_tail"},
    FixtureImage{2, "graph_middle.dylib", "_maccompat_middle_init", "_maccompat_graph_middle"},
    FixtureImage{0, "graph_root.dylib", "_maccompat_root_init", "_maccompat_root_state"},
};
constexpr std::size_t provider_index = fixtures.size();

using Sentinels = std::array<const std::byte*, fixtures.size()>;
using Offsets = std::array<std::uint64_t, fixtures.size()>;
using Values = std::array<unsigned, fixtures.size()>;

constexpr Values initial_values{42, 17, 19};
constexpr std::array<Values, fixtures.size()> expected_after{Values{43, 17, 19}, Values{43, 18, 19},
                                                             Values{43, 18, 20}};

std::optional<std::uint64_t> symbol_offset(const logic_compat::macho::Inspection& image,
                                           const logic_compat::macho::MappedImage& mapping,
                                           std::string_view name)
{
    const auto symbol = std::ranges::find(image.symbols, name, &logic_compat::macho::Symbol::name);
    if (symbol == image.symbols.end() || symbol->value < mapping.guest_base() ||
        symbol->value - mapping.guest_base() >= mapping.size())
    {
        return std::nullopt;
    }
    return symbol->value - mapping.guest_base();
}

bool locate_fixture_symbols(const BoundGraph& bound, Sentinels& sentinels, Offsets& offsets,
                            std::string_view root_name = fixtures.back().filename,
                            std::size_t image_count = fixtures.size())
{
    if (bound.mappings().size() != image_count)
    {
        return false;
    }
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        const auto& fixture = fixtures[index];
        const auto& path = bound.graph().images[fixture.index].path;
        const auto expected_name = fixture.index == 0 ? root_name : fixture.filename;
        if (path.filename() != expected_name)
        {
            return false;
        }
        const auto image = logic_compat::macho::inspect_file(path, {.collect_symbols = true});
        if (!image)
        {
            return false;
        }
        const auto& mapping = bound.mappings()[fixture.index];
        const auto sentinel = symbol_offset(*image, mapping, fixture.sentinel);
        const auto initializer = symbol_offset(*image, mapping, fixture.initializer);
        if (!sentinel || !initializer)
        {
            return false;
        }
        sentinels[index] = mapping.host_base() + *sentinel;
        offsets[index] = *initializer;
    }
    return true;
}

Values sentinel_values(const Sentinels& sentinels)
{
    return {std::to_integer<unsigned>(*sentinels[0]), std::to_integer<unsigned>(*sentinels[1]),
            std::to_integer<unsigned>(*sentinels[2])};
}

bool invoke_fixture_plan(const BoundGraph& bound, const Sentinels& sentinels,
                         const Offsets& offsets)
{
    const auto& plan = bound.initializers();
    if (!plan || plan->size() != fixtures.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        if ((*plan)[index].image_index != fixtures[index].index ||
            (*plan)[index].target_offset != offsets[index])
        {
            return false;
        }
    }

    // This uses the Intel Darwin argument shape with synthetic fixture values,
    // without providing or exposing any process globals.
    using Entry =
        void (*)(int, const char**, const char**, const char**, const MaccompatFixtureProgramVars*);
    const char* argv[]{"fixture", nullptr};
    const char* envp[]{"environment", nullptr};
    const char* apple[]{"apple", nullptr};
    for (std::size_t index = 0; index < fixtures.size(); ++index)
    {
        const auto& init = (*plan)[index];
        auto* const target = bound.mappings()[init.image_index].host_base() + init.target_offset;
        reinterpret_cast<Entry>(target)(1, argv, envp, apple, nullptr);
        if (sentinel_values(sentinels) != expected_after[index])
        {
            std::cerr << "unexpected sentinels after " << fixtures[index].filename << '\n';
            return false;
        }
    }
    return true;
}

int run_case(bool invalid)
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / (invalid ? "invalid" : "valid");
    const auto bound = logic_compat::macho::bind_graph(root / fixtures.back().filename, root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_fixture_symbols(*bound, sentinels, offsets) ||
        sentinel_values(sentinels) != initial_values)
    {
        std::cerr << "fixture symbols or initial sentinels did not match\n";
        return EXIT_FAILURE;
    }
    const bool called = invoke_fixture_plan(*bound, sentinels, offsets);
    if (invalid)
    {
        if (called || bound->initializers() ||
            bound->initializers().error().code != ErrorCode::malformed ||
            bound->initializers().error().message.find("initializer target is outside") ==
                std::string::npos ||
            sentinel_values(sentinels) != initial_values)
        {
            return EXIT_FAILURE;
        }
        std::cerr << "invalid plan rejected; sentinels stayed 42,17,19\n";
        return EXIT_SUCCESS;
    }
    if (!called)
    {
        if (!bound->initializers())
        {
            std::cerr << bound->initializers().error().message << '\n';
        }
        return EXIT_FAILURE;
    }
    std::cerr << "tail then middle then root; sentinels reached 43,18,20\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, ExecutesInDependencyOrder)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_case(false)), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "tail then middle then root; sentinels reached 43,18,20");
    std::cout << "Child verified tail then middle then root: 43,18,20\n";
}

TEST(MachOInitializerFixtureDeathTest, RejectsInvalidPlanBeforeCallingAnyInitializer)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_case(true)), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "invalid plan rejected; sentinels stayed 42,17,19");
    std::cout << "Child rejected invalid plan: 42,17,19 unchanged\n";
}

std::optional<int> invoke_fixture_main(const BoundGraph& bound, const Sentinels& sentinels,
                                       const Offsets& offsets)
{
    const auto& entry = bound.main_entry();
    if (!entry || !*entry || (*entry)->stack_size != 0)
    {
        return std::nullopt;
    }
    const auto& mapping = bound.mappings().front();
    const auto image = logic_compat::macho::inspect_file(bound.graph().images.front().path,
                                                         {.collect_symbols = true});
    if (!image ||
        symbol_offset(*image, mapping, "_maccompat_fixture_main") != (*entry)->target_offset ||
        !invoke_fixture_plan(bound, sentinels, offsets))
    {
        return std::nullopt;
    }
    using Entry = int (*)(int, const char**, const char**, const char**);
    const char* argv[]{"fixture", "entry", nullptr};
    const char* envp[]{"environment", nullptr};
    const char* apple[]{"apple", nullptr};
    auto* const target = mapping.host_base() + (*entry)->target_offset;
    return reinterpret_cast<Entry>(target)(2, argv, envp, apple);
}

int run_main_case(bool invalid)
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / (invalid ? "invalid-entry" : "startup");
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_fixture_symbols(*bound, sentinels, offsets, "graph_main") ||
        sentinel_values(sentinels) != initial_values)
    {
        return EXIT_FAILURE;
    }
    const auto result = invoke_fixture_main(*bound, sentinels, offsets);
    if (invalid)
    {
        if (result || bound->main_entry() ||
            bound->main_entry().error().code != ErrorCode::malformed ||
            bound->main_entry().error().message.find("LC_MAIN target is outside") ==
                std::string::npos ||
            !bound->initializers() || bound->initializers()->size() != fixtures.size() ||
            sentinel_values(sentinels) != initial_values)
        {
            return EXIT_FAILURE;
        }
        std::cerr << "invalid LC_MAIN rejected; sentinels stayed 42,17,19\n";
        return EXIT_SUCCESS;
    }
    if (!result || sentinel_values(sentinels) != Values{43, 18, 21})
    {
        if (!bound->main_entry())
        {
            std::cerr << bound->main_entry().error().message << '\n';
        }
        return EXIT_FAILURE;
    }
    std::cerr << "after tail, middle, and root initializers, LC_MAIN returned " << *result << '\n';
    return *result;
}

TEST(MachOInitializerFixtureDeathTest, ReachesExecutableMainAfterInitializers)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_main_case(false)), ::testing::ExitedWithCode(73),
                "after tail, middle, and root initializers, LC_MAIN returned 73");
    std::cout << "Child observed fixture LC_MAIN return status 73 after all initializers\n";
}

TEST(MachOInitializerFixtureDeathTest, RejectsInvalidMainBeforeRunningInitializers)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_main_case(true)), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "invalid LC_MAIN rejected; sentinels stayed 42,17,19");
    std::cout << "Child rejected invalid LC_MAIN: 42,17,19 unchanged\n";
}

std::byte* writable_fixture_slot(const BoundGraph& bound, std::size_t index, std::string_view name,
                                 std::size_t width)
{
    const auto image = logic_compat::macho::inspect_file(bound.graph().images[index].path,
                                                         {.collect_symbols = true});
    const auto& mapping = bound.mappings()[index];
    if (!image)
    {
        return nullptr;
    }
    const auto offset = symbol_offset(*image, mapping, name);
    if (!offset || width > mapping.size() - *offset)
    {
        return nullptr;
    }
    const auto guest_address = mapping.guest_base() + *offset;
    constexpr auto read_write = 3U;
    const bool writable = std::ranges::any_of(
        image->segments,
        [&](const auto& segment)
        {
            return (segment.initial_protection & read_write) == read_write &&
                   guest_address >= segment.virtual_address && width <= segment.virtual_size &&
                   guest_address - segment.virtual_address <= segment.virtual_size - width;
        });
    return writable ? mapping.host_base() + *offset : nullptr;
}

bool locate_bridge_fixture(const BoundGraph& bound, std::string_view provider, Sentinels& sentinels,
                           Offsets& offsets)
{
    return locate_fixture_symbols(bound, sentinels, offsets, "graph_main", provider_index + 1) &&
           sentinel_values(sentinels) == initial_values &&
           bound.graph().images[provider_index].path.filename() == provider;
}

int run_getpid_case()
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / "pid";
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_bridge_fixture(*bound, "libmaccompat_pid.dylib", sentinels, offsets))
    {
        return EXIT_FAILURE;
    }

    using HostGetpid = std::int32_t (*)();
    const HostGetpid callback = logic_compat_darwin_getpid;
    auto* const bridge = writable_fixture_slot(*bound, provider_index,
                                               "_maccompat_fixture_host_getpid", sizeof(callback));
    auto* const pid_slot =
        writable_fixture_slot(*bound, 0, "_maccompat_fixture_pid", sizeof(std::int32_t));
    if (!bridge || !pid_slot)
    {
        return EXIT_FAILURE;
    }
    // Wire only the callback slot of the freshly cross-linked fixture provider.
    std::memcpy(bridge, &callback, sizeof(callback));
    if (invoke_fixture_main(*bound, sentinels, offsets) != 73 ||
        sentinel_values(sentinels) != Values{43, 18, 21})
    {
        return EXIT_FAILURE;
    }
    std::int32_t guest_pid = 0;
    std::memcpy(&guest_pid, pid_slot, sizeof(guest_pid));
    const auto child_pid = ::getpid();
    const auto parent_pid = ::getppid();
    if (guest_pid != child_pid || guest_pid == parent_pid)
    {
        std::cerr << "unexpected guest PID " << guest_pid << " for Linux child " << child_pid
                  << " (parent " << parent_pid << ")\n";
        return EXIT_FAILURE;
    }
    std::cout << "Mach-O getpid returned " << guest_pid << "; Linux child PID " << child_pid
              << ", parent PID " << parent_pid << '\n'
              << std::flush;
    std::cerr << "guest PID matched Linux child, not parent\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, DarwinGetpidReportsTheLinuxChild)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_getpid_case()), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "guest PID matched Linux child, not parent");
}

class FixturePipe
{
  public:
    FixturePipe() = default;
    FixturePipe(const FixturePipe&) = delete;
    FixturePipe& operator=(const FixturePipe&) = delete;

    ~FixturePipe()
    {
        for (const int descriptor : descriptors_)
        {
            if (descriptor >= 0)
            {
                ::close(descriptor);
            }
        }
    }

    bool open()
    {
        return ::pipe2(descriptors_.data(), O_CLOEXEC | O_NONBLOCK) == 0;
    }
    int reader() const
    {
        return descriptors_[0];
    }
    int writer() const
    {
        return descriptors_[1];
    }

  private:
    std::array<int, 2> descriptors_{-1, -1};
};

bool fill_pipe(int descriptor)
{
    const int capacity = ::fcntl(descriptor, F_GETPIPE_SZ);
    if (capacity <= 0 || capacity > 1024 * 1024)
    {
        return false;
    }
    const std::vector<std::byte> padding(static_cast<std::size_t>(capacity));
    return ::write(descriptor, padding.data(), padding.size()) == capacity;
}

int run_write_case()
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / "write";
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_bridge_fixture(*bound, "libmaccompat_write.dylib", sentinels, offsets))
    {
        return EXIT_FAILURE;
    }
    using Write = std::int64_t (*)(int, const void*, std::size_t);
    using Error = int* (*)();
    const Write write_callback = logic_compat_darwin_write;
    const Error error_callback = logic_compat_darwin_error;
    auto* const write_slot = writable_fixture_slot(*bound, provider_index,
                                                   "_maccompat_fixture_host_write", sizeof(Write));
    auto* const error_slot = writable_fixture_slot(*bound, provider_index,
                                                   "_maccompat_fixture_host_error", sizeof(Error));
    auto* const state_slot =
        writable_fixture_slot(*bound, 0, "_maccompat_fixture_write", sizeof(MaccompatWriteFixture));
    FixturePipe output;
    FixturePipe full;
    if (!write_slot || !error_slot || !state_slot || !output.open() || !full.open() ||
        !fill_pipe(full.writer()))
    {
        return EXIT_FAILURE;
    }
    MaccompatWriteFixture state{};
    state.output_fd = output.writer();
    state.full_fd = full.writer();
    std::memcpy(write_slot, &write_callback, sizeof(write_callback));
    std::memcpy(error_slot, &error_callback, sizeof(error_callback));
    std::memcpy(state_slot, &state, sizeof(state));
    if (invoke_fixture_main(*bound, sentinels, offsets) != 73)
    {
        return EXIT_FAILURE;
    }
    std::memcpy(&state, state_slot, sizeof(state));
    constexpr std::string_view expected = MACCOMPAT_FIXTURE_WRITE_PAYLOAD;
    std::array<char, expected.size() + 1> output_bytes{};
    const auto count = ::read(output.reader(), output_bytes.data(), output_bytes.size());
    if (count != static_cast<ssize_t>(expected.size()) ||
        std::string_view(output_bytes.data(), expected.size()) != expected ||
        state.written != count || state.success_errno != 123 || state.invalid_result != -1 ||
        state.invalid_errno != 9 || state.blocked_result != -1 || state.blocked_errno != 35)
    {
        std::cerr << "guest write mismatch: bytes=" << state.written
                  << " success errno=" << state.success_errno
                  << " invalid errno=" << state.invalid_errno
                  << " full pipe errno=" << state.blocked_errno << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "Mach-O write delivered " << state.written
              << " expected bytes; Darwin EBADF=" << state.invalid_errno
              << ", EAGAIN=" << state.blocked_errno << '\n'
              << std::flush;
    std::cerr << "guest write and Darwin errno matched\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, DarwinWriteReportsPipeDataAndTranslatedErrors)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_write_case()), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "guest write and Darwin errno matched");
}

TEST(DarwinWriteAdapter, DoesNotOverwriteHostErrno)
{
    const auto saved_host = errno;
    const auto saved_guest = *logic_compat_darwin_error();
    errno = EINVAL;
    const auto result = logic_compat_darwin_write(-1, nullptr, 0);
    const auto host_error = errno;
    const auto guest_error = *logic_compat_darwin_error();
    *logic_compat_darwin_error() = saved_guest;
    errno = saved_host;
    EXPECT_EQ(result, -1);
    EXPECT_EQ(host_error, EINVAL);
    EXPECT_EQ(guest_error, 9);
}

bool install_objc_bridge(const BoundGraph& bound)
{
    const auto& objc_bridge = logic_compat::objc_provider;
    auto* const slot = writable_fixture_slot(bound, provider_index, "_maccompat_fixture_host_objc",
                                             sizeof(objc_bridge));
    constexpr auto& ownership = logic_compat::objc_ownership_provider;
    auto* const ownership_slot = writable_fixture_slot(
        bound, provider_index, "_maccompat_host_objc_ownership", sizeof(ownership));
    if (!slot || !ownership_slot)
    {
        return false;
    }
    std::memcpy(slot, &objc_bridge, sizeof(objc_bridge));
    std::memcpy(ownership_slot, &ownership, sizeof(ownership));
    return true;
}

int run_objc_case()
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / "objc";
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_bridge_fixture(*bound, "libmaccompat_objc.dylib", sentinels, offsets))
    {
        return EXIT_FAILURE;
    }
    MaccompatObjcFixtureResult result{};
    auto* const result_slot =
        writable_fixture_slot(*bound, 0, "_maccompat_fixture_objc_result", sizeof(result));
    constexpr auto& pool = logic_compat::objc_pool_provider;
    auto* const pool_slot =
        writable_fixture_slot(*bound, provider_index, "_maccompat_host_objc_pool", sizeof(pool));
    constexpr auto& weak_provider = logic_compat::objc_weak_provider;
    auto* const weak_slot = writable_fixture_slot(
        *bound, provider_index, "_maccompat_host_objc_weak", sizeof(weak_provider));
    using MoveWeak = void (*)(MaccompatObject*, MaccompatObject*);
    constexpr MoveWeak move_weak = &logic_compat_objc_move_weak;
    auto* const move_slot = writable_fixture_slot(*bound, provider_index,
                                                  "_maccompat_host_move_weak", sizeof(move_weak));
    if (!pool_slot || !weak_slot || !move_slot || !result_slot || !install_objc_bridge(*bound))
    {
        return EXIT_FAILURE;
    }
    std::memcpy(pool_slot, &pool, sizeof(pool));
    std::memcpy(weak_slot, &weak_provider, sizeof(weak_provider));
    std::memcpy(move_slot, &move_weak, sizeof(move_weak));
    const auto status = invoke_fixture_main(*bound, sentinels, offsets);
    std::memcpy(&result, result_slot, sizeof(result));
    constexpr std::array order{MaccompatPoolSecond, MaccompatPoolReentrant, MaccompatPoolFirst,
                               MaccompatPoolOuter};
    if (result.value != MACCOMPAT_FIXTURE_OBJC_VALUE || result.signature_rejected != 1 ||
        result.missing_rejected != 1 || result.autorelease_identity != 1 ||
        result.releases_before_pop != 0 || result.inner_release_count != 3 ||
        result.outer_value != MACCOMPAT_FIXTURE_OBJC_VALUE ||
        result.release_count != MaccompatPoolObjectCount ||
        !std::ranges::equal(result.release_order, order) ||
        logic_compat_objc_get_class("MaccompatFixtureRoot"))
    {
        std::cerr << "Objective-C fixture: status=" << status.value_or(-1)
                  << ", autorelease identity=" << result.autorelease_identity
                  << ", releases before/after inner/after outer pop=" << result.releases_before_pop
                  << '/' << result.inner_release_count << '/' << result.release_count
                  << ", outer answer=0x" << std::hex << result.outer_value << std::dec
                  << ", release order:";
        for (const auto receiver : result.release_order)
        {
            std::cerr << ' ' << receiver;
        }
        std::cerr << '\n';
        return EXIT_FAILURE;
    }
    if (result.retain_identity != 1 || result.counted_autorelease_identity != 1 ||
        result.deallocs_after_pop != 0 || result.counted_class_survived != 1 ||
        result.retained_value != MACCOMPAT_FIXTURE_OBJC_VALUE || result.dealloc_count != 1 ||
        result.dealloc_arguments_matched != 1 || result.counted_class_removed != 1 ||
        logic_compat_objc_get_class("MaccompatFixtureCounted"))
    {
        std::cerr << "counted fixture: status=" << status.value_or(-1)
                  << ", retain/autorelease identities=" << result.retain_identity << '/'
                  << result.counted_autorelease_identity
                  << ", deallocs after pop/final release=" << result.deallocs_after_pop << '/'
                  << result.dealloc_count
                  << ", dealloc arguments=" << result.dealloc_arguments_matched
                  << ", post-pop answer=0x" << std::hex << result.retained_value << std::dec
                  << ", class survived/removed=" << result.counted_class_survived << '/'
                  << result.counted_class_removed << '\n';
        return EXIT_FAILURE;
    }
    const auto& strong = result.strong_slot;
    if (strong.old_deallocs != 1 || strong.replacement_deallocs != 1 ||
        strong.unexpected_deallocs != 0 || strong.old_saw_replacement != 1 ||
        strong.replacement_saw_nil != 1 ||
        strong.value_after_replacement != MACCOMPAT_FIXTURE_OBJC_VALUE ||
        strong.value_after_self_assignment != MACCOMPAT_FIXTURE_OBJC_VALUE ||
        logic_compat_objc_get_class("MaccompatFixtureStrongSlot"))
    {
        std::cerr << "strong slot fixture: status=" << status.value_or(-1)
                  << ", old/replacement/unexpected deallocs=" << strong.old_deallocs << '/'
                  << strong.replacement_deallocs << '/' << strong.unexpected_deallocs
                  << ", old saw replacement=" << strong.old_saw_replacement
                  << ", replacement saw nil=" << strong.replacement_saw_nil
                  << ", answers after replacement/self-assignment=0x" << std::hex
                  << strong.value_after_replacement << "/0x" << strong.value_after_self_assignment
                  << std::dec << '\n';
        return EXIT_FAILURE;
    }
    const auto& weak = result.weak_slot;
    if (weak.both_saw_old != 1 || weak.deallocs_after_old_release != 1 ||
        weak.witness_cleared != 1 || weak.loaded_replacement != 1 ||
        weak.retained_load_kept_replacement != 1 || weak.replacement_cleared != 1 ||
        weak.deallocs != 2 || weak.unexpected_deallocs != 0 || weak.disposed_pair_cleared != 1 ||
        logic_compat_objc_get_class("MaccompatFixtureWeakSlot"))
    {
        std::cerr << "weak slot fixture: status=" << status.value_or(-1)
                  << ", both saw old=" << weak.both_saw_old
                  << ", deallocs after old/final/unexpected=" << weak.deallocs_after_old_release
                  << '/' << weak.deallocs << '/' << weak.unexpected_deallocs
                  << ", old witness nil=" << weak.witness_cleared
                  << ", loaded/held replacement=" << weak.loaded_replacement << '/'
                  << weak.retained_load_kept_replacement
                  << ", slot nil after final release=" << weak.replacement_cleared
                  << ", both nil after disposal=" << weak.disposed_pair_cleared << '\n';
        return EXIT_FAILURE;
    }
    const auto& transfer = result.weak_transfer;
    if (status != 73 || transfer.copy_preserved_source != 1 ||
        transfer.copy_survived_reassignment != 1 || transfer.move_cleared_source != 1 ||
        transfer.disposal_cleared_only_moved != 1 ||
        transfer.release_cleared_copy_and_reused_source != 1 ||
        logic_compat_objc_get_class("MaccompatFixtureWeakTransfer"))
    {
        std::cerr << "weak transfer fixture: status=" << status.value_or(-1)
                  << ", copy preserved source/survived reassignment="
                  << transfer.copy_preserved_source << '/' << transfer.copy_survived_reassignment
                  << ", move cleared source=" << transfer.move_cleared_source
                  << ", disposal cleared only move destination="
                  << transfer.disposal_cleared_only_moved
                  << ", release cleared copy and reused source="
                  << transfer.release_cleared_copy_and_reused_source << '\n';
        return EXIT_FAILURE;
    }
    std::cout
        << "Mach-O objc_msgSend returned 0x" << std::hex << result.value << std::dec
        << "; inner pool released second, reentrant, first; outer answered before its "
           "release; retained object answered after pop and deallocated once on final "
           "release; both classes removed\n"
        << "Mach-O strong slot: replacement survived reentrant release and self-assignment; "
           "each object deallocated once, final dealloc observed nil\n"
        << "Mach-O weak slot: final release cleared the old witness, then the reassigned "
           "slot; direct disposal cleared both reused slots\n"
        << "Mach-O objc_copyWeak: copy survived reassignment and cleared on final release\n"
        << "Mach-O objc_moveWeak: source became nil and was reused; disposal cleared only the "
           "destination; final release cleared the reused source\n"
        << std::flush;
    std::cerr << "Objective-C fixture dispatch matched\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, ObjectiveCRegistersAndDispatchesAWordMethod)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_objc_case()), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "Objective-C fixture dispatch matched");
}

int run_static_objc_case(std::string_view variant, bool relative,
                         std::string_view expected_error = {})
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / variant;
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    const bool super_send = variant == "super_objc" || variant == "invalid-super-ref";
    const auto provider = super_send ? "libmaccompat_super_objc.dylib"
                          : relative ? "libmaccompat_relative_objc.dylib"
                                     : "libmaccompat_static_objc.dylib";
    if (!locate_bridge_fixture(*bound, provider, sentinels, offsets) ||
        logic_compat_objc_get_class("MaccompatStaticRoot") ||
        logic_compat_objc_get_class("MaccompatStaticChild"))
    {
        return EXIT_FAILURE;
    }
    const auto cls = logic_compat::objc::register_image(*bound, 0);
    if (!expected_error.empty())
    {
        if (cls || cls.error().code != ErrorCode::malformed ||
            cls.error().message.find(expected_error) == std::string::npos ||
            logic_compat_objc_get_class("MaccompatStaticRoot") ||
            logic_compat_objc_get_class("MaccompatStaticChild") ||
            sentinel_values(sentinels) != initial_values)
        {
            return EXIT_FAILURE;
        }
        std::cerr << "malformed Objective-C metadata rejected before registration\n";
        return EXIT_SUCCESS;
    }
    if (!cls)
    {
        std::cerr << cls.error().message << '\n';
        return EXIT_FAILURE;
    }
    constexpr std::array results{
        std::pair{"_maccompat_fixture_static_result", MACCOMPAT_FIXTURE_OBJC_VALUE},
        std::pair{"_maccompat_fixture_class_result", MACCOMPAT_FIXTURE_OBJC_CLASS_VALUE},
        std::pair{"_maccompat_fixture_override_result", MACCOMPAT_FIXTURE_OVERRIDE_VALUE},
        std::pair{"_maccompat_fixture_inherited_result", MACCOMPAT_FIXTURE_INHERITED_VALUE},
    };
    const auto child = logic_compat_objc_get_class("MaccompatStaticChild");
    if (super_send)
    {
        const auto lookup = &logic_compat_objc_lookup_super_imp;
        const auto slot = bound->writable_export(provider_index, "_maccompat_host_lookup_super",
                                                 sizeof(decltype(lookup)));
        if (!slot)
        {
            return EXIT_FAILURE;
        }
        std::memcpy(*slot, &lookup, sizeof(decltype(lookup)));
        const auto leaf = logic_compat_objc_allocate(child, "SuperLookupLeaf", 0);
        logic_compat_objc_register(leaf);
        const auto object = logic_compat_objc_create_instance(leaf, 0);
        const auto selector = logic_compat_objc_selector("answer");
        const auto from_leaf = lookup(object, leaf, selector);
        const auto from_child = lookup(object, child, selector);
        const bool lexical_ok = object && from_leaf && from_child && from_leaf != from_child &&
                                !lookup(object, *cls, selector) &&
                                !lookup(object, child, logic_compat_objc_selector("missing"));
        logic_compat_objc_dispose_object(object);
        logic_compat_objc_dispose_class(leaf);
        if (!lexical_ok)
        {
            return EXIT_FAILURE;
        }
    }
    const bool ready = child && install_objc_bridge(*bound);
    const auto status = ready ? invoke_fixture_main(*bound, sentinels, offsets) : std::nullopt;
    logic_compat_objc_dispose_class(*cls);
    const bool root_kept_while_child_exists =
        logic_compat_objc_get_class("MaccompatStaticRoot") == *cls;
    logic_compat_objc_dispose_class(child);
    logic_compat_objc_dispose_class(*cls);
    if (status != 73 || !root_kept_while_child_exists ||
        logic_compat_objc_get_class("MaccompatStaticRoot") ||
        logic_compat_objc_get_class("MaccompatStaticChild"))
    {
        return EXIT_FAILURE;
    }
    for (const auto& [name, expected] : results)
    {
        MaccompatObjcWord result = 0;
        const auto* const slot = writable_fixture_slot(*bound, 0, name, sizeof(result));
        if (!slot)
        {
            return EXIT_FAILURE;
        }
        std::memcpy(&result, slot, sizeof(result));
        if (result != expected)
        {
            std::cerr << name << " returned unexpected word 0x" << std::hex << result << '\n';
            return EXIT_FAILURE;
        }
    }
    std::cout
        << (relative ? "Relative" : "Traditional")
        << " Objective-C method lists: subclass override=0x1234, inherited class method=0x5678\n"
        << std::flush;
    std::cerr << "compiler-generated Objective-C message matched\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, RegistersCompilerEmittedObjectiveCMetadata)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("static_objc", false)),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "compiler-generated Objective-C message matched");
}

TEST(MachOInitializerFixtureDeathTest, SuperSendsPreserveReceiverAndReturnWordAndRectangle)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("super_objc", true)),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "compiler-generated Objective-C message matched");
    std::cout << "[super answer] selected the root IMP with the child instance and child class "
                 "receivers\n";
    std::cout << "[super rectForIndex:scale:] verified origin (-13, 2.75), size (19.5, 47.25), "
                 "child receiver and selector\n";
    std::cout << "[self rectForIndex:scale:] verified origin (17, -1.25), size (3, 4), "
                 "child override, receiver and selector\n";
}

TEST(MachOInitializerFixtureDeathTest, RejectsInvalidLexicalSuperReference)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("invalid-super-ref", true, "super")),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "malformed Objective-C metadata rejected before registration");
}

TEST(MachOInitializerFixtureDeathTest, RejectsMalformedObjectiveCMetadataBeforeRegistration)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("invalid-objc", false,
                                                "exactly one Objective-C method entry")),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "malformed Objective-C metadata rejected before registration");
    std::cout << "Child rejected malformed Objective-C metadata before registration\n";
}

TEST(MachOInitializerFixtureDeathTest, DispatchesCompilerEmittedRelativeObjectiveCMethod)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("relative_objc", true)),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "compiler-generated Objective-C message matched");
}

TEST(MachOInitializerFixtureDeathTest, RejectsMalformedMetaclassBeforeRegistration)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("invalid-metaclass", false, "metaclass layout")),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "malformed Objective-C metadata rejected before registration");
    std::cout << "Child rejected malformed root metaclass before registration\n";
}

TEST(MachOInitializerFixtureDeathTest, RejectsMalformedRelativeObjectiveCOffsetsBeforeRegistration)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    constexpr std::array cases{
        std::pair{"invalid-relative-selector", "selector offset"},
        std::pair{"invalid-relative-type", "type offset"},
        std::pair{"invalid-relative-implementation", "implementation offset"},
    };
    for (const auto& [variant, error] : cases)
    {
        SCOPED_TRACE(variant);
        ASSERT_EXIT(std::_Exit(run_static_objc_case(variant, true, error)),
                    ::testing::ExitedWithCode(EXIT_SUCCESS),
                    "malformed Objective-C metadata rejected before registration");
    }
    std::cout << "Child rejected malformed selector, type and implementation offsets before "
                 "registration\n";
}

TEST(MachOInitializerFixtureDeathTest, RejectsCyclicSuperclassLinksBeforeRegistration)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("invalid-superclass", false, "superclass link")),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "malformed Objective-C metadata rejected before registration");
    ASSERT_EXIT(std::_Exit(run_static_objc_case("invalid-meta-superclass", false,
                                                "metaclass superclass or isa link")),
                ::testing::ExitedWithCode(EXIT_SUCCESS),
                "malformed Objective-C metadata rejected before registration");
    std::cout << "Child rejected self-referential class and metaclass superclass links "
                 "before publishing either class\n";
}

int run_cfstring_case()
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / "cfstring";
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_bridge_fixture(*bound, "libmaccompat_cfstring.dylib", sentinels, offsets))
    {
        return EXIT_FAILURE;
    }
    const MaccompatCFStringBridge bridge{logic_compat_cf_string_create_with_c_string,
                                         logic_compat_cf_string_get_length,
                                         logic_compat_cf_release};
    auto* const bridge_slot = writable_fixture_slot(
        *bound, provider_index, "_maccompat_fixture_host_cfstring", sizeof(bridge));
    const auto* const mixed_slot =
        writable_fixture_slot(*bound, 0, "_maccompat_fixture_cf_length", sizeof(MaccompatCFIndex));
    const auto* const empty_slot = writable_fixture_slot(
        *bound, 0, "_maccompat_fixture_cf_empty_length", sizeof(MaccompatCFIndex));
    if (!bridge_slot || !mixed_slot || !empty_slot)
    {
        return EXIT_FAILURE;
    }
    std::memcpy(bridge_slot, &bridge, sizeof(bridge));
    if (invoke_fixture_main(*bound, sentinels, offsets) != 73)
    {
        return EXIT_FAILURE;
    }
    MaccompatCFIndex mixed = 0;
    MaccompatCFIndex empty = 0;
    std::memcpy(&mixed, mixed_slot, sizeof(mixed));
    std::memcpy(&empty, empty_slot, sizeof(empty));
    if (mixed != 4 || empty != 0)
    {
        std::cerr << "unexpected guest CFString lengths: " << mixed << ", " << empty << '\n';
        return EXIT_FAILURE;
    }
    std::cerr << "guest CFString lengths and invalid-input checks matched\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, CoreFoundationCreatesMeasuresAndReleasesUtf8Strings)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    // Normal process exit allows LeakSanitizer to check unreleased CFStrings.
    ASSERT_EXIT(std::exit(run_cfstring_case()), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "guest CFString lengths and invalid-input checks matched");
    std::cout << "Mach-O CFString: UTF-16 lengths 4 and 0; released both strings; "
                 "rejected malformed UTF-8 and unsupported encoding\n";
}

int run_source_case()
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / "runloop";
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_bridge_fixture(*bound, "libmaccompat_runloop.dylib", sentinels, offsets))
    {
        return EXIT_FAILURE;
    }
    auto* const bridge_slot = writable_fixture_slot(
        *bound, provider_index, "_maccompat_fixture_host_run_loop", sizeof(MaccompatRunLoopBridge));
    const auto* const result_slot = writable_fixture_slot(
        *bound, 0, "_maccompat_fixture_run_loop_result", sizeof(MaccompatRunLoopResult));
    if (!bridge_slot || !result_slot)
    {
        return EXIT_FAILURE;
    }
    const auto mode = logic_compat_cf_string_create_with_c_string(
        nullptr, "kCFRunLoopDefaultMode", MACCOMPAT_CF_STRING_ENCODING_UTF8);
    if (!mode)
    {
        return EXIT_FAILURE;
    }
    const MaccompatRunLoopBridge bridge{logic_compat_cf_run_loop_get_current,
                                        logic_compat_cf_run_loop_source_create,
                                        logic_compat_cf_run_loop_add_source,
                                        logic_compat_cf_run_loop_remove_source,
                                        logic_compat_cf_run_loop_source_signal,
                                        logic_compat_cf_run_loop_run_in_mode,
                                        logic_compat_cf_run_loop_stop,
                                        logic_compat_cf_release,
                                        mode};
    std::memcpy(bridge_slot, &bridge, sizeof(bridge));
    const auto status = invoke_fixture_main(*bound, sentinels, offsets);
    logic_compat_cf_release(mode);
    MaccompatRunLoopResult result{};
    std::memcpy(&result, result_slot, sizeof(result));
    if (status != 73 || result.calls != 1 || result.stopped != MACCOMPAT_CF_RUN_LOOP_STOPPED ||
        result.unsignaled != MACCOMPAT_CF_RUN_LOOP_TIMED_OUT ||
        result.removed != MACCOMPAT_CF_RUN_LOOP_FINISHED)
    {
        std::cerr << "unexpected guest run-loop outcome: " << result.calls << " calls; status "
                  << result.stopped << ", " << result.unsignaled << ", " << result.removed << '\n';
        return EXIT_FAILURE;
    }
    std::cerr << "guest run-loop callback and stop matched\n";
    return EXIT_SUCCESS;
}

TEST(MachOInitializerFixtureDeathTest, CoreFoundationSourceDeliversOnceAndStops)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::exit(run_source_case()), ::testing::ExitedWithCode(EXIT_SUCCESS),
                "guest run-loop callback and stop matched");
    std::cout << "Mach-O CFRunLoop: two signals, one callback; stopped (2), then timed out (3), "
                 "then finished (1) after removal\n";
}

#ifdef LOGIC_TEST_WINDOW_FIXTURE
bool install_coregraphics_bridge(const BoundGraph& bound, std::size_t index)
{
    constexpr MaccompatCoreGraphicsBridge bridge{CGContextSetRGBFillColor, CGContextFillRect};
    auto* const slot =
        writable_fixture_slot(bound, index, "_maccompat_host_coregraphics", sizeof(bridge));
    const auto& state = logic_compat::graphics_state_provider;
    auto* const state_slot =
        writable_fixture_slot(bound, index, "_maccompat_host_graphics_state", sizeof(state));
    const auto clip = &CGContextClipToRect;
    auto* const clip_slot =
        writable_fixture_slot(bound, index, "_maccompat_host_clip_to_rect", sizeof(decltype(clip)));
    const auto translate = &CGContextTranslateCTM;
    auto* const translation_slot = writable_fixture_slot(
        bound, index, "_maccompat_host_translate_ctm", sizeof(decltype(translate)));
    const auto scale = &CGContextScaleCTM;
    auto* const scale_slot =
        writable_fixture_slot(bound, index, "_maccompat_host_scale_ctm", sizeof(decltype(scale)));
    if (!slot || !state_slot || !clip_slot || !translation_slot || !scale_slot)
    {
        return false;
    }
    std::memcpy(slot, &bridge, sizeof(bridge));
    std::memcpy(state_slot, &state, sizeof(state));
    std::memcpy(clip_slot, &clip, sizeof(decltype(clip)));
    std::memcpy(translation_slot, &translate, sizeof(decltype(translate)));
    std::memcpy(scale_slot, &scale, sizeof(decltype(scale)));
    return true;
}

int run_window_case()
{
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / "window";
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    if (!locate_bridge_fixture(*bound, "libmaccompat_window.dylib", sentinels, offsets))
    {
        return EXIT_FAILURE;
    }
    const MaccompatWindowBridge bridge{open_fixture_window, present_fixture_frame,
                                       logic_compat_window_wait, logic_compat_window_wait_event,
                                       destroy_fixture_window};
    auto* const bridge_slot = writable_fixture_slot(
        *bound, provider_index, "_maccompat_fixture_host_window", sizeof(bridge));
    if (!bridge_slot || !install_objc_bridge(*bound))
    {
        return EXIT_FAILURE;
    }
    std::memcpy(bridge_slot, &bridge, sizeof(bridge));
    const auto cls = logic_compat::objc::register_image(*bound, 0);
    if (!cls)
    {
        std::cerr << cls.error().message << '\n';
        return EXIT_FAILURE;
    }
    const auto status = invoke_fixture_main(*bound, sentinels, offsets);
    logic_compat_objc_dispose_class(*cls);
    if (status != 73 || !fixture_window_completed())
    {
        std::cerr << "fixture window did not repaint after Space and close cleanly\n";
        return EXIT_FAILURE;
    }
    std::cerr << "guest received Space, repainted, handled close, and returned 73\n";
    return *status;
}

TEST(MachOInitializerFixtureDeathTest, WindowRepaintsAfterSpaceAndExitsCleanly)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::exit(run_window_case()), ::testing::ExitedWithCode(73),
                "guest received Space, repainted, handled close, and returned 73");
    std::cout << "Mach-O Objective-C window fixture repainted after Space, destroyed its window, "
                 "and exited with 73\n";
}

template <bool GuestAllocates, bool RunApp = false> int run_nswindow_case()
{
    static_assert(!RunApp || GuestAllocates);
    constexpr auto bundle = RunApp ? "app_loop" : GuestAllocates ? "guest_nswindow" : "nswindow";
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    if (!directory)
    {
        return EXIT_FAILURE;
    }
    const auto root = std::filesystem::path(directory) / bundle;
    const auto bound = logic_compat::macho::bind_graph(root / "graph_main", root);
    if (!bound)
    {
        std::cerr << bound.error().message << '\n';
        return EXIT_FAILURE;
    }
    Sentinels sentinels{};
    Offsets offsets{};
    const auto dylib = std::string("libmaccompat_") + bundle + ".dylib";
    if (!locate_bridge_fixture(*bound, dylib, sentinels, offsets) || !install_objc_bridge(*bound))
    {
        return EXIT_FAILURE;
    }
    constexpr int width =
        GuestAllocates && !RunApp ? MACCOMPAT_GUEST_NSWINDOW_WIDTH : MACCOMPAT_FIXTURE_WINDOW_WIDTH;
    constexpr int height = GuestAllocates && !RunApp ? MACCOMPAT_GUEST_NSWINDOW_HEIGHT
                                                     : MACCOMPAT_FIXTURE_WINDOW_HEIGHT;
    constexpr const char* title = GuestAllocates ? "" : MACCOMPAT_FIXTURE_WINDOW_TITLE;
    auto window = []()
    {
        if constexpr (GuestAllocates)
        {
            return logic_compat::appkit::Window();
        }
        else
        {
            return logic_compat::appkit::Window(MACCOMPAT_FIXTURE_WINDOW_TITLE,
                                                MACCOMPAT_FIXTURE_WINDOW_WIDTH,
                                                MACCOMPAT_FIXTURE_WINDOW_HEIGHT);
        }
    }();
    if (!window.registered() || (window.receiver() == nullptr) != GuestAllocates)
    {
        return EXIT_FAILURE;
    }
    if constexpr (!GuestAllocates)
    {
        MaccompatObjcWord untouched = 123;
        if (logic_compat_objc_try_send_word(window.receiver(), logic_compat_objc_selector("close"),
                                            &untouched) ||
            untouched != 123)
        {
            return EXIT_FAILURE;
        }
    }
    std::optional<logic_compat::appkit::Application> application;
    MaccompatNSWindowBridge bridge{.receiver = window.receiver(),
                                   .context = &window,
                                   .wait_for_close = nullptr,
                                   .post_close = nullptr,
                                   .verify_frame = nullptr};
    if constexpr (RunApp)
    {
        if (!application.emplace(window).registered() ||
            !install_coregraphics_bridge(*bound, provider_index))
        {
            return EXIT_FAILURE;
        }
        bridge.post_close = []()
        {
            return request_fixture_window_close(width, height, title) ? 1 : 0;
        };
        bridge.verify_frame = [](int after_space)
        {
            return verify_app_fixture_frame(after_space != 0) ? 1 : 0;
        };
    }
    else
    {
        bridge.wait_for_close = [](void* context)
        {
            return request_fixture_window_close(width, height, title)
                       ? static_cast<logic_compat::appkit::Window*>(context)->wait_for_close(1000)
                       : MACCOMPAT_WINDOW_ERROR;
        };
    }
    auto* const slot = writable_fixture_slot(*bound, provider_index,
                                             "_maccompat_fixture_host_nswindow", sizeof(bridge));
    if (!slot)
    {
        return EXIT_FAILURE;
    }
    const auto cls = logic_compat::objc::register_image(*bound, 0);
    if (!cls)
    {
        std::cerr << cls.error().message << '\n';
        return EXIT_FAILURE;
    }
    std::memcpy(slot, &bridge, sizeof(bridge));
    const auto status = invoke_fixture_main(*bound, sentinels, offsets);
    logic_compat_objc_dispose_class(*cls);
    if (status != 73 || !verify_fixture_window_destroyed() ||
        (window.receiver() == nullptr) != GuestAllocates ||
        !logic_compat_objc_get_class("NSWindow"))
    {
        return EXIT_FAILURE;
    }
    std::cerr
        << (RunApp ? "Guest NSView drawRect: repainted after Space and both closes were handled\n"
            : GuestAllocates
                ? "Guest NSWindow allocation, initialization, close and release matched\n"
                : "NSWindow orderFront:, isVisible and close matched\n");
    return *status;
}

TEST(MachOInitializerFixtureDeathTest, NSWindowOrdersFrontAndCloses)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::exit(run_nswindow_case<false>()), ::testing::ExitedWithCode(73),
                "NSWindow orderFront:, isVisible and close matched");
    std::cout << "Mach-O NSWindow changed from hidden to visible to closed and exited with 73\n";
}

TEST(MachOInitializerFixtureDeathTest, GuestNSWindowInitializesContentRectAndReleases)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::exit(run_nswindow_case<true>()), ::testing::ExitedWithCode(73),
                "Guest NSWindow allocation, initialization, close and release matched");
    std::cout << "Mach-O guest initialized, showed, closed and released its NSWindow; exit 73\n";
}

TEST(MachOInitializerFixtureDeathTest, GuestNSViewDrawsAfterSpaceAndHandlesNativeClose)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    ASSERT_EXIT(std::exit((run_nswindow_case<true, true>())), ::testing::ExitedWithCode(73),
                "Guest NSView drawRect: repainted after Space and both closes were handled");
    std::cout
        << "Mach-O NSView drew both frames with CGContextFillRect; guest vetoed the first close, "
           "accepted the second and exited with 73\n";
}

TEST(MachOInitializerFixture, RejectsUnverifiedImportedClassReferencesBeforePublication)
{
    using logic_compat::objc::ImportedClass;
    const auto* directory = std::getenv("MACCOMPAT_TEST_FIXTURE_DIR");
    ASSERT_NE(directory, nullptr);
    const auto root = std::filesystem::path(directory) / "standalone_gui";
    const auto bound = logic_compat::macho::bind_graph(
        root / "ColorWindow", root / "root",
        logic_compat::macho::AbsoluteInstallNames::under_provider_root);
    ASSERT_TRUE(bound) << bound.error().message;
    const auto& imports = bound->class_imports();
    ASSERT_EQ(imports.size(), 2U);
    ASSERT_EQ(imports[0].provider_index, imports[1].provider_index);
    const auto provider = imports[0].provider_index;
    EXPECT_FALSE(bound->writable_export(provider, "_NSApp", bound->mappings()[provider].size()));
    EXPECT_FALSE(bound->writable_export(provider, "_nonexistent", sizeof(MaccompatObject)));
    EXPECT_FALSE(bound->writable_export(0, "_main", sizeof(MaccompatObject)));
    const std::array allowed{ImportedClass{provider, "NSApplication"},
                             ImportedClass{provider, "NSWindow"},
                             ImportedClass{provider, "NSView"}};

    logic_compat::appkit::Window window;
    ASSERT_TRUE(window.registered());
    const auto missing = logic_compat::objc::register_image(*bound, 0, allowed);
    ASSERT_FALSE(missing);
    EXPECT_EQ(missing.error().code, ErrorCode::unsupported_objc_metadata);
    EXPECT_EQ(logic_compat_objc_get_class("WindowDelegate"), nullptr);

    logic_compat::appkit::Application application(window);
    ASSERT_TRUE(application.registered());
    const std::array wrong_provider{ImportedClass{0, "NSApplication"}, ImportedClass{0, "NSWindow"},
                                    ImportedClass{provider, "NSView"}};
    const auto unauthorized = logic_compat::objc::register_image(*bound, 0, wrong_provider);
    ASSERT_FALSE(unauthorized);
    EXPECT_EQ(unauthorized.error().code, ErrorCode::unsupported_objc_metadata);
    EXPECT_EQ(logic_compat_objc_get_class("WindowDelegate"), nullptr);

    auto* const slot = bound->mappings()[0].host_base() + imports[0].slot_offset;
    std::memcpy(slot, &imports[1].target, sizeof(std::uintptr_t));
    const auto changed = logic_compat::objc::register_image(*bound, 0, allowed);
    ASSERT_FALSE(changed);
    EXPECT_EQ(changed.error().code, ErrorCode::malformed);
    EXPECT_EQ(logic_compat_objc_get_class("WindowDelegate"), nullptr);

    std::memcpy(slot, &imports[0].target, sizeof(std::uintptr_t));
    const auto host_view = logic_compat_objc_get_class("NSView");
    ASSERT_NE(host_view, nullptr);
    const auto expect_unpublished = [&]
    {
        EXPECT_EQ(logic_compat_objc_get_class("WindowDelegate"), nullptr);
        EXPECT_EQ(logic_compat_objc_get_class("ColorView"), nullptr);
        EXPECT_EQ(logic_compat_objc_get_class("NSView"), host_view);
    };
    auto wrong_view_provider = allowed;
    wrong_view_provider.back().provider_index = 0;
    EXPECT_FALSE(logic_compat::objc::register_image_classes(*bound, 0, wrong_view_provider));
    expect_unpublished();

    const auto& links = bound->objc_data_imports();
    ASSERT_EQ(links.size(), 3U);
    for (const auto& link : links)
    {
        ASSERT_EQ(link.image_index, 0U);
        ASSERT_EQ(link.provider_index, provider);
        auto* const field = bound->mappings().front().host_base() + link.slot_offset;
        std::memset(field, 0, sizeof(link.target));
        EXPECT_FALSE(logic_compat::objc::register_image_classes(*bound, 0, allowed));
        expect_unpublished();
        std::memcpy(field, &link.target, sizeof(link.target));
    }
    const auto superclass_bind =
        std::ranges::find(links, logic_compat::macho::ObjcDataBindKind::class_object,
                          &logic_compat::macho::BoundObjcDataImport::kind);
    ASSERT_NE(superclass_bind, links.end());
    ASSERT_GE(superclass_bind->slot_offset, sizeof(std::uintptr_t));
    auto* const local_isa = bound->mappings().front().host_base() + superclass_bind->slot_offset -
                            sizeof(std::uintptr_t);
    std::uintptr_t saved_isa;
    std::memcpy(&saved_isa, local_isa, sizeof(saved_isa));
    std::memcpy(local_isa, &superclass_bind->target, sizeof(saved_isa));
    EXPECT_FALSE(logic_compat::objc::register_image_classes(*bound, 0, allowed));
    expect_unpublished();
    std::memcpy(local_isa, &saved_isa, sizeof(saved_isa));
    for (const auto& [fixture, diagnostic] : {std::pair{"wrong-kind", "NSView inheritance bind"},
                                              std::pair{"wrong-second-method", "method encoding"}})
    {
        const auto invalid = logic_compat::macho::bind_graph(
            root / fixture, root / "root",
            logic_compat::macho::AbsoluteInstallNames::under_provider_root);
        ASSERT_TRUE(invalid) << invalid.error().message;
        const auto rejected = logic_compat::objc::register_image_classes(*invalid, 0, allowed);
        ASSERT_FALSE(rejected);
        EXPECT_NE(rejected.error().message.find(diagnostic), std::string::npos);
        expect_unpublished();
    }
    // Fail the second allocation after the independent delegate has been staged.
    const auto reserved = logic_compat_objc_allocate(host_view, "ColorView", 0);
    ASSERT_NE(reserved, nullptr);
    EXPECT_FALSE(logic_compat::objc::register_image_classes(*bound, 0, allowed));
    expect_unpublished();
    logic_compat_objc_dispose_class(reserved);
    const auto registered = logic_compat::objc::register_image_classes(*bound, 0, allowed);
    ASSERT_TRUE(registered) << registered.error().message;
    for (const auto& imported : imports)
    {
        MaccompatClass handle{};
        std::memcpy(&handle, bound->mappings().front().host_base() + imported.slot_offset,
                    sizeof(MaccompatClass));
        EXPECT_EQ(handle, logic_compat_objc_get_class(imported.class_name.c_str()));
    }
    EXPECT_EQ(registered->front(), logic_compat_objc_get_class("WindowDelegate"));
    EXPECT_EQ(registered->back(), logic_compat_objc_get_class("ColorView"));
    logic_compat::objc::dispose_image_classes(*registered);
    expect_unpublished();
}

#endif

} // namespace
