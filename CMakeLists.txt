cmake_minimum_required(VERSION 3.25)
project(LogicCompat LANGUAGES C CXX ASM)

if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU" OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "Use GCC and G++ (see the dev preset).")
endif()
message(STATUS "G++ ${CMAKE_CXX_COMPILER_VERSION}: ${CMAKE_CXX_COMPILER}")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    execute_process(COMMAND "${CCACHE_PROGRAM}" --version RESULT_VARIABLE ccache_status
        OUTPUT_QUIET ERROR_QUIET)
    if(ccache_status STREQUAL "0")
        foreach(lang C CXX)
            if(NOT DEFINED CMAKE_${lang}_COMPILER_LAUNCHER)
                set(CMAKE_${lang}_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
            endif()
        endforeach()
    endif()
endif()

include(CheckLinkerFlag)
find_program(MOLD_PROGRAM mold)
if(MOLD_PROGRAM)
    check_linker_flag(CXX "-fuse-ld=mold" GCC_CAN_LINK_WITH_MOLD)
    if(GCC_CAN_LINK_WITH_MOLD)
        add_link_options(-fuse-ld=mold)
    endif()
endif()

add_library(logic_warnings INTERFACE)
target_compile_options(logic_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Werror -Werror=unused-variable -Werror=unused-const-variable)

add_library(logic_options INTERFACE)
set(LOGIC_SANITIZER "" CACHE STRING "Instrument the build: address,undefined or thread")
if(LOGIC_SANITIZER)
    if(NOT LOGIC_SANITIZER MATCHES "^(address,undefined|thread)$")
        message(FATAL_ERROR "Unsupported LOGIC_SANITIZER: ${LOGIC_SANITIZER}")
    endif()
    # Instrument both sides of calls into vendored libraries.
    add_compile_options(-O1 -g "-fsanitize=${LOGIC_SANITIZER}" -fno-omit-frame-pointer)
    add_link_options("-fsanitize=${LOGIC_SANITIZER}")
else()
    target_compile_options(logic_options INTERFACE
        "$<$<CONFIG:Debug>:-Og;-ggdb3;-fno-omit-frame-pointer>")
    add_compile_definitions("$<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>")
endif()

option(LOGIC_BUILD_SDL "Build the vendored SDL GUI library" OFF)
option(LOGIC_GNUSTEP
    "Build the vendored GNUstep Objective-C runtime and Foundation and the guest runtime on them" ON)
option(LOGIC_GNUSTEP_GUI
    "Build the vendored GNUstep AppKit and its X11 backend (needs LOGIC_GNUSTEP)" ON)
if(NOT LOGIC_GNUSTEP)
    set(LOGIC_GNUSTEP_GUI OFF)
endif()
option(LOGIC_USE_STD_FORMAT "Use GCC libstdc++ std::format in spdlog" OFF)
include(CTest)
option(LOGIC_TEST_GUEST_INITIALIZERS "Test locally cross-linked Mach-O fixtures" OFF)
add_subdirectory(third_party)

add_library(logic_macho
    src/loader/macho_dependencies.cpp src/loader/macho_dyld_info.cpp src/loader/macho_exports.cpp
    src/loader/macho_initializers.cpp src/loader/macho_inspector.cpp src/loader/macho_mapping.cpp
    src/loader/macho_text_stub.cpp)
target_include_directories(logic_macho PUBLIC include)
target_link_libraries(logic_macho PRIVATE logic_warnings logic_options)

add_library(logic_darwin src/darwin/io.cpp src/darwin/process.cpp)
target_include_directories(logic_darwin PUBLIC include)
target_link_libraries(logic_darwin PRIVATE logic_warnings logic_options)

add_library(logic_objc src/objc/image.cpp src/objc/runtime.cpp src/objc/autorelease_pool.cpp)
target_include_directories(logic_objc PUBLIC include)
target_link_libraries(logic_objc PUBLIC logic_macho PRIVATE logic_warnings logic_options)

add_library(logic_objc_darwin
    src/objc/darwin/image.cpp src/objc/darwin/messenger.S src/objc/darwin/runtime.cpp)
target_include_directories(logic_objc_darwin PUBLIC include)
target_link_libraries(logic_objc_darwin PUBLIC logic_macho PRIVATE logic_warnings logic_options)

add_library(logic_corefoundation src/corefoundation/run_loop.cpp src/corefoundation/string.cpp)
target_include_directories(logic_corefoundation PUBLIC include)
target_link_libraries(logic_corefoundation PRIVATE logic_warnings logic_options)

add_library(logic_logging src/logging/logging.cpp)
target_include_directories(logic_logging PUBLIC include)
if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
    set(LOGIC_COMPAT_SPDLOG_ACTIVE_LEVEL SPDLOG_LEVEL_INFO)
else()
    set(LOGIC_COMPAT_SPDLOG_ACTIVE_LEVEL SPDLOG_LEVEL_TRACE)
endif()
target_compile_definitions(logic_logging PUBLIC
    SPDLOG_ACTIVE_LEVEL=${LOGIC_COMPAT_SPDLOG_ACTIVE_LEVEL})
target_link_libraries(logic_logging
    PUBLIC spdlog::spdlog
    PRIVATE logic_warnings logic_options)

add_library(logic_nib src/appkit/nib_archive.cpp)
target_include_directories(logic_nib PUBLIC include)
target_link_libraries(logic_nib PRIVATE logic_warnings logic_options)

add_library(logic_runtime
    src/runtime/bundle.cpp src/runtime/host_images.cpp src/runtime/launch.cpp)
target_include_directories(logic_runtime PUBLIC include)
target_link_libraries(logic_runtime
    PUBLIC logic_macho PRIVATE logic_warnings logic_options logic_objc_darwin logic_logging)

if(LOGIC_BUILD_SDL)
    add_library(logic_window src/platform/linux/sdl_window.cpp)
    target_include_directories(logic_window PUBLIC include)
    target_link_libraries(logic_window PRIVATE logic_warnings logic_options logic_logging SDL3::SDL3)
    add_library(logic_appkit src/appkit/application.cpp src/appkit/window.cpp
        src/coregraphics/draw_context.cpp)
    target_include_directories(logic_appkit PUBLIC include)
    target_link_libraries(logic_appkit PRIVATE logic_warnings logic_options logic_window logic_objc logic_logging)
    add_executable(macho-run src/tools/macho_run/main.cpp)
    target_link_libraries(macho-run PRIVATE logic_warnings logic_options logic_appkit logic_objc
        logic_darwin logic_logging logic_runtime)
endif()

add_executable(macho-inspect src/tools/macho_inspect/main.cpp)
target_link_libraries(macho-inspect
    PRIVATE logic_warnings logic_options logic_macho logic_logging)

if(BUILD_TESTING)
    if(LOGIC_BUILD_SDL)
        add_executable(graphics-state-unit-tests
            tests/unit/graphics_state_test.cpp tests/unit/quiet_death_tests.cpp)
        target_link_libraries(graphics-state-unit-tests PRIVATE logic_warnings logic_options logic_appkit GTest::gtest_main)
        add_test(NAME graphics-state.unit COMMAND graphics-state-unit-tests)
        set_tests_properties(graphics-state.unit PROPERTIES LABELS "fast;unit")
    endif()
    add_executable(objc-pool-unit-tests
        tests/unit/objc_pool_test.cpp tests/unit/quiet_death_tests.cpp)
    target_link_libraries(objc-pool-unit-tests PRIVATE logic_warnings logic_options logic_objc GTest::gtest_main)
    add_test(NAME objc-pool.unit COMMAND objc-pool-unit-tests)
    set_tests_properties(objc-pool.unit PROPERTIES LABELS "fast;unit")

    add_executable(objc-darwin-unit-tests
        tests/unit/objc_darwin_test.cpp tests/unit/quiet_death_tests.cpp)
    target_link_libraries(objc-darwin-unit-tests
        PRIVATE logic_warnings logic_options logic_objc_darwin GTest::gtest_main)
    add_test(NAME objc-darwin.unit COMMAND objc-darwin-unit-tests)
    set_tests_properties(objc-darwin.unit PROPERTIES LABELS "fast;unit")

    add_executable(nib-archive-unit-tests tests/unit/nib_archive_test.cpp)
    target_link_libraries(nib-archive-unit-tests
        PRIVATE logic_warnings logic_options logic_nib GTest::gtest_main)
    add_test(NAME nib-archive.unit COMMAND nib-archive-unit-tests)
    set_tests_properties(nib-archive.unit PROPERTIES LABELS "fast;unit")

    add_executable(macho-inspector-unit-tests
        tests/unit/macho_dependencies_test.cpp tests/unit/macho_dyld_info_test.cpp
        tests/unit/macho_inspector_test.cpp tests/unit/macho_mapping_test.cpp)
    target_link_libraries(macho-inspector-unit-tests
        PRIVATE logic_warnings logic_options logic_macho GTest::gtest_main)
    if(BUILD_SHARED_LIBS)
        # The linker can only wrap references linked into the test executable.
        target_sources(macho-inspector-unit-tests PRIVATE src/loader/macho_mapping.cpp)
    endif()
    target_link_options(macho-inspector-unit-tests PRIVATE "LINKER:--wrap=mprotect")
    add_test(NAME macho-inspector.unit COMMAND macho-inspector-unit-tests)
    set_tests_properties(macho-inspector.unit PROPERTIES LABELS "fast;unit")

    add_executable(logging-unit-tests tests/unit/logging_test.cpp)
    target_link_libraries(logging-unit-tests
        PRIVATE logic_warnings logic_options logic_logging GTest::gtest_main)
    add_test(NAME logging.unit COMMAND logging-unit-tests)
    set_tests_properties(logging.unit PROPERTIES LABELS "fast;unit")

    add_test(NAME logging.compile-time-format-check
        COMMAND "${CMAKE_COMMAND}"
            "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
            "-DBINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}"
            "-DLOGIC_USE_STD_FORMAT=${LOGIC_USE_STD_FORMAT}"
            -P "${CMAKE_SOURCE_DIR}/tests/compile_time_format_check.cmake")
    set_tests_properties(logging.compile-time-format-check PROPERTIES LABELS "fast;unit")

    add_executable(macho-inspector-cli-smoke tests/integration/cli_smoke.cpp)
    target_link_libraries(macho-inspector-cli-smoke
        PRIVATE logic_warnings logic_options GTest::gtest_main)
    add_dependencies(macho-inspector-cli-smoke macho-inspect)
    add_test(NAME macho-inspector.cli-smoke COMMAND macho-inspector-cli-smoke
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:macho-inspect>")
    set_tests_properties(macho-inspector.cli-smoke PROPERTIES LABELS "integration")

    if(LOGIC_TEST_GUEST_INITIALIZERS)
        find_program(LOGIC_FIXTURE_CLANG NAMES clang-21 clang REQUIRED)
        find_program(LOGIC_FIXTURE_LD64 NAMES ld64.lld-21 ld64.lld REQUIRED)
        find_program(LOGIC_FIXTURE_PYTHON NAMES python3 REQUIRED)
        add_executable(macho-initializer-fixture-test tests/integration/macho_initializer_fixture.cpp)
        target_link_libraries(macho-initializer-fixture-test
            PRIVATE logic_warnings logic_options logic_macho logic_darwin logic_objc
                    logic_corefoundation GTest::gtest_main)
        if(LOGIC_BUILD_SDL)
            add_library(window-fixture-support STATIC tests/integration/sdl_window_fixture.cpp)
            target_link_libraries(window-fixture-support PUBLIC logic_window PRIVATE logic_warnings logic_options SDL3::SDL3)
            target_link_libraries(macho-initializer-fixture-test PRIVATE window-fixture-support logic_appkit logic_window SDL3::SDL3)
            target_compile_definitions(macho-initializer-fixture-test PRIVATE LOGIC_TEST_WINDOW_FIXTURE)
            if(SDL_X11)
                find_package(X11 REQUIRED)
                target_link_libraries(window-fixture-support PRIVATE X11::X11)
                target_compile_definitions(window-fixture-support PUBLIC LOGIC_TEST_X11_CLOSE)
                add_executable(color-window-observer tests/integration/color_window_observer.cpp)
                target_link_libraries(color-window-observer PRIVATE logic_warnings logic_options window-fixture-support)
                add_test(NAME macho-run.color-window
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_color_window.sh"
                        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:color-window-observer>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
                set_tests_properties(macho-run.color-window PROPERTIES LABELS "integration" TIMEOUT 30 SKIP_RETURN_CODE 77)
            endif()
        endif()
        add_executable(objc-darwin-fixture-test tests/integration/objc_darwin_fixture.cpp)
        target_link_libraries(objc-darwin-fixture-test
            PRIVATE logic_warnings logic_options logic_runtime logic_objc_darwin GTest::gtest)
        add_test(NAME objc-darwin.fixture
            COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_objc_darwin_fixture.sh"
                "$<TARGET_FILE:objc-darwin-fixture-test>" "${LOGIC_FIXTURE_CLANG}"
                "${LOGIC_FIXTURE_LD64}")
        set_tests_properties(objc-darwin.fixture PROPERTIES LABELS "integration" TIMEOUT 30)
        find_program(LOGIC_FIXTURE_OBJDUMP NAMES llvm-objdump-21 llvm-objdump)
        find_program(LOGIC_FIXTURE_NM NAMES llvm-nm-21 llvm-nm)
        if(LOGIC_FIXTURE_OBJDUMP AND LOGIC_FIXTURE_NM)
            add_test(NAME macho-inspector.dyld-info-oracle
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_dyld_info_oracle.sh"
                    "$<TARGET_FILE:macho-inspect>" "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}"
                    "${LOGIC_FIXTURE_PYTHON}" "${LOGIC_FIXTURE_OBJDUMP}")
            set_tests_properties(macho-inspector.dyld-info-oracle
                PROPERTIES LABELS "integration" TIMEOUT 30)
        endif()
        add_test(NAME macho-initializer.fixture
            COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_macho_initializer_fixture.sh"
                "$<TARGET_FILE:macho-initializer-fixture-test>" "${LOGIC_FIXTURE_CLANG}"
                "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}" "${LOGIC_BUILD_SDL}")
        set_tests_properties(macho-initializer.fixture PROPERTIES LABELS "integration" TIMEOUT 30)
    endif()
endif()

if(LOGIC_GNUSTEP)
    add_library(logic_objc_gnustep
        src/objc/darwin/image.cpp src/objc/darwin/messenger.S src/objc/gnu/adapter.cpp)
    target_include_directories(logic_objc_gnustep PUBLIC include)
    target_link_libraries(logic_objc_gnustep
        PUBLIC logic_macho logic_gnustep_base PRIVATE logic_warnings logic_options)
    add_library(logic_runtime_gnustep
        src/runtime/bundle.cpp src/runtime/elf_exports.cpp src/runtime/gnustep_images.cpp
        src/runtime/launch.cpp)
    target_include_directories(logic_runtime_gnustep PUBLIC include)
    target_link_libraries(logic_runtime_gnustep PUBLIC logic_macho
        PRIVATE logic_warnings logic_options logic_objc_gnustep logic_logging)
    if(LOGIC_GNUSTEP_GUI)
        # Objective-C glue for GNUstep's AppKit. GCC cannot compile it here, so
        # clang builds it into a shared library with the project's warnings.
        set(appkit_support "${CMAKE_BINARY_DIR}/lib/liblogic_appkit_support.so")
        set(appkit_support_sources
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/coregraphics.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/events.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/policy.m")
        set(gnustep_prefix "${CMAKE_BINARY_DIR}/gnustep")
        add_custom_command(OUTPUT "${appkit_support}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
            COMMAND ${LOGIC_OBJC_CLANG} -shared -fPIC -g -O1 -Wall -Wextra -Wpedantic -Werror
                -fobjc-runtime=gnustep-2.0 -fblocks -fexceptions -fobjc-exceptions -pthread
                -D_NATIVE_OBJC_EXCEPTIONS -DGNUSTEP -DGNUSTEP_BASE_LIBRARY=1 -DGNU_GUI_LIBRARY=1
                -DGNUSTEP_RUNTIME=1 -D_NONFRAGILE_ABI=1
                -isystem "${gnustep_prefix}/include" ${appkit_support_sources}
                -L "${gnustep_prefix}/lib" -lgnustep-gui -lgnustep-base -lobjc
                "-Wl,-rpath,${gnustep_prefix}/lib" -Wl,-soname,liblogic_appkit_support.so
                -o "${appkit_support}"
            DEPENDS ${appkit_support_sources} src/appkit/gnustep/support.h
                vendored_gnustep_gui vendored_gnustep_back
            VERBATIM)
        add_custom_target(logic_appkit_support_build DEPENDS "${appkit_support}")
        add_library(logic_appkit_support SHARED IMPORTED GLOBAL)
        set_target_properties(logic_appkit_support PROPERTIES
            IMPORTED_LOCATION "${appkit_support}" IMPORTED_SONAME liblogic_appkit_support.so)
        add_dependencies(logic_appkit_support logic_appkit_support_build)
        target_sources(logic_runtime_gnustep PRIVATE src/appkit/gnustep_appkit.cpp)
        target_compile_definitions(logic_runtime_gnustep PRIVATE LOGIC_GNUSTEP_GUI)
        target_link_libraries(logic_runtime_gnustep
            PRIVATE logic_nib logic_gnustep_gui logic_appkit_support)
    endif()
    add_executable(macho-run-gnustep src/tools/macho_run/hosted_main.cpp)
    target_link_libraries(macho-run-gnustep
        PRIVATE logic_warnings logic_options logic_runtime_gnustep logic_logging)

    if(BUILD_TESTING)
        add_executable(gnustep-foundation-probe tests/integration/gnustep_foundation_probe.cpp)
        target_link_libraries(gnustep-foundation-probe
            PRIVATE logic_warnings logic_options GTest::gtest_main logic_gnustep_base)
        add_test(NAME gnustep-foundation.probe COMMAND gnustep-foundation-probe)
        # See the suppression file: one upstream lock-order report, by module.
        set(gnustep_test_environment
            "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/tsan-gnustep.supp"
            "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/lsan-gnustep-back.supp:print_suppressions=0")
        set_tests_properties(gnustep-foundation.probe PROPERTIES LABELS "integration"
            ENVIRONMENT "${gnustep_test_environment}")
        if(LOGIC_TEST_GUEST_INITIALIZERS)
            add_executable(objc-gnustep-fixture-test tests/integration/objc_darwin_fixture.cpp)
            target_compile_definitions(objc-gnustep-fixture-test PRIVATE LOGIC_TEST_GNUSTEP)
            target_link_libraries(objc-gnustep-fixture-test PRIVATE logic_warnings logic_options
                logic_runtime_gnustep logic_objc_gnustep GTest::gtest)
            add_test(NAME objc-gnustep.fixture
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_objc_darwin_fixture.sh"
                    "$<TARGET_FILE:objc-gnustep-fixture-test>" "${LOGIC_FIXTURE_CLANG}"
                    "${LOGIC_FIXTURE_LD64}" foundation)
            set_tests_properties(objc-gnustep.fixture PROPERTIES LABELS "integration" TIMEOUT 60
                ENVIRONMENT "${gnustep_test_environment}")
            if(LOGIC_GNUSTEP_GUI)
                add_test(NAME gnustep-appkit.nib-application
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_nib_app_fixture.sh"
                        "$<TARGET_FILE:macho-run-gnustep>"
                        "$<TARGET_FILE:objc-gnustep-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
                set_tests_properties(gnustep-appkit.nib-application PROPERTIES
                    LABELS "integration" TIMEOUT 60 SKIP_RETURN_CODE 77
                    ENVIRONMENT "${gnustep_test_environment}")
                if(TARGET color-window-observer)
                    add_test(NAME gnustep-appkit.window
                        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_appkit_window_fixture.sh"
                            "$<TARGET_FILE:macho-run-gnustep>"
                            "$<TARGET_FILE:objc-gnustep-fixture-test>"
                            "$<TARGET_FILE:color-window-observer>"
                            "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
                    set_tests_properties(gnustep-appkit.window PROPERTIES
                        LABELS "integration" TIMEOUT 60 SKIP_RETURN_CODE 77
                        ENVIRONMENT "${gnustep_test_environment}")
                endif()
            endif()
        endif()
    endif()
endif()

option(LOGIC_BUILD_BENCHMARKS "Build standalone logging performance benchmarks" OFF)
if(LOGIC_BUILD_BENCHMARKS)
    add_executable(logging-bench benchmarks/logging_bench.cpp)
    target_link_libraries(logging-bench
        PRIVATE logic_warnings logic_options logic_logging spdlog::spdlog)
    target_compile_definitions(logging-bench PRIVATE LOGIC_BENCH_WRAP_ALLOCATORS=1)
    target_link_options(logging-bench PRIVATE
        "LINKER:--wrap=malloc"
        "LINKER:--wrap=calloc"
        "LINKER:--wrap=realloc")
endif()
