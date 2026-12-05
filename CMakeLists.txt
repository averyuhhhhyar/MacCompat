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

option(LOGIC_BUILD_SDL "Build the vendored SDL library, which nothing uses at present" OFF)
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

add_library(logic_darwin src/darwin/assert.cpp src/darwin/io.cpp src/darwin/process.cpp)
target_include_directories(logic_darwin PUBLIC include)
target_link_libraries(logic_darwin PRIVATE logic_warnings logic_options)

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

add_executable(macho-inspect src/tools/macho_inspect/main.cpp)
target_link_libraries(macho-inspect
    PRIVATE logic_warnings logic_options logic_macho logic_logging)

if(BUILD_TESTING)
    add_executable(darwin-io-unit-tests tests/unit/darwin_io_test.cpp)
    target_link_libraries(darwin-io-unit-tests
        PRIVATE logic_warnings logic_options logic_darwin GTest::gtest_main)
    add_test(NAME darwin-io.unit COMMAND darwin-io-unit-tests)
    set_tests_properties(darwin-io.unit PROPERTIES LABELS "fast;unit")

    add_executable(nib-archive-unit-tests tests/unit/nib_archive_test.cpp)
    target_link_libraries(nib-archive-unit-tests
        PRIVATE logic_warnings logic_options logic_nib GTest::gtest_main)
    add_test(NAME nib-archive.unit COMMAND nib-archive-unit-tests)
    set_tests_properties(nib-archive.unit PROPERTIES LABELS "fast;unit")

    add_executable(imageio-format-unit-tests tests/unit/imageio_format_test.cpp)
    target_link_libraries(imageio-format-unit-tests
        PRIVATE logic_warnings logic_options GTest::gtest_main)
    add_test(NAME imageio-format.unit COMMAND imageio-format-unit-tests)
    set_tests_properties(imageio-format.unit PROPERTIES LABELS "fast;unit")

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

    add_executable(cf-string-encoding-unit-tests
        tests/unit/cf_string_encoding_test.cpp src/runtime/cf_string_encoding.cpp)
    target_link_libraries(cf-string-encoding-unit-tests
        PRIVATE logic_warnings logic_options GTest::gtest_main)
    add_test(NAME cf-string-encoding.unit COMMAND cf-string-encoding-unit-tests)
    set_tests_properties(cf-string-encoding.unit PROPERTIES LABELS "fast;unit")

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
            PRIVATE logic_warnings logic_options logic_macho GTest::gtest_main)
        add_test(NAME macho-initializer.fixture
            COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_macho_initializer_fixture.sh"
                "$<TARGET_FILE:macho-initializer-fixture-test>" "${LOGIC_FIXTURE_CLANG}"
                "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
        set_tests_properties(macho-initializer.fixture PROPERTIES LABELS "integration" TIMEOUT 30)
    endif()
endif()

if(LOGIC_GNUSTEP)
    set(gnustep_prefix "${CMAKE_BINARY_DIR}/gnustep")
    set(gnustep_support_flags
        -fPIC -g -O1 -Wall -Wextra -Wpedantic -Werror
        -fobjc-runtime=gnustep-2.0 -fblocks -fexceptions -fobjc-exceptions -pthread
        -D_NATIVE_OBJC_EXCEPTIONS -DGNUSTEP -DGNUSTEP_BASE_LIBRARY=1
        -DGNUSTEP_RUNTIME=1 -D_NONFRAGILE_ABI=1
        -isystem "${gnustep_prefix}/include")
    set(runtime_support_sanitizer "")
    if(LOGIC_SANITIZER)
        list(APPEND runtime_support_sanitizer "-fsanitize=${LOGIC_SANITIZER}" -fno-omit-frame-pointer)
    endif()
    set(runtime_support "${CMAKE_BINARY_DIR}/lib/liblogic_runtime_support.so")
    add_custom_command(OUTPUT "${runtime_support}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
        COMMAND ${LOGIC_OBJC_CLANG} -shared ${gnustep_support_flags} ${runtime_support_sanitizer}
            -fobjc-arc -isystem "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libdispatch/src/BlocksRuntime"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/cf_bundle.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/cf_preferences.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/core_data_descriptors.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/dispatch_bridge.m"
            "$<TARGET_FILE:logic_native_dispatch>" -L "${gnustep_prefix}/lib" -lgnustep-base -lobjc
            "-Wl,-rpath,${gnustep_prefix}/lib" -Wl,-soname,liblogic_runtime_support.so
            -o "${runtime_support}"
        DEPENDS src/runtime/dispatch_bridge.m src/runtime/dispatch_bridge.h
            src/runtime/cf_bundle.m src/runtime/cf_bundle.h
            src/runtime/cf_preferences.m src/runtime/cf_preferences.h
            src/runtime/core_data_descriptors.m
            "$<TARGET_FILE:logic_native_dispatch>" vendored_gnustep_base
        VERBATIM)
    add_custom_target(logic_runtime_support_build DEPENDS "${runtime_support}")
    add_library(logic_runtime_support SHARED IMPORTED GLOBAL)
    set_target_properties(logic_runtime_support PROPERTIES
        IMPORTED_LOCATION "${runtime_support}" IMPORTED_SONAME liblogic_runtime_support.so)
    add_dependencies(logic_runtime_support logic_runtime_support_build)

    add_library(logic_objc
        src/objc/darwin/image.cpp src/objc/darwin/messenger.S src/objc/gnu/adapter.cpp)
    target_include_directories(logic_objc PUBLIC include)
    target_link_libraries(logic_objc
        PUBLIC logic_macho logic_gnustep_base PRIVATE logic_warnings logic_options)
    add_library(logic_runtime
        src/runtime/application_services_image.cpp src/runtime/bundle.cpp
        src/runtime/cf_string_encoding.cpp
        src/runtime/elf_exports.cpp src/runtime/gnustep_images.cpp
        src/runtime/launch.cpp src/runtime/os_log_image.cpp
        src/runtime/security_image.cpp src/runtime/service_management_image.cpp)
    target_include_directories(logic_runtime PUBLIC include)
    target_link_libraries(logic_runtime PUBLIC logic_macho
        PRIVATE logic_warnings logic_options logic_objc logic_darwin logic_logging
            logic_runtime_support)
    if(LOGIC_GNUSTEP_GUI)
        # Objective-C glue for GNUstep's AppKit. GCC cannot compile it here, so
        # clang builds it into a shared library with the project's warnings.
        find_package(LibXml2 2.14 REQUIRED)
        add_library(logic_webkit_notes STATIC src/appkit/gnustep/webkit_notes.c)
        target_link_libraries(logic_webkit_notes PRIVATE logic_warnings logic_options LibXml2::LibXml2)
        set_target_properties(logic_webkit_notes PROPERTIES POSITION_INDEPENDENT_CODE ON)
        if(BUILD_TESTING)
            add_executable(webkit-notes-unit-tests tests/unit/webkit_notes_test.cpp)
            target_link_libraries(webkit-notes-unit-tests
                PRIVATE logic_warnings logic_options logic_webkit_notes GTest::gtest_main)
            add_test(NAME webkit-notes.unit COMMAND webkit-notes-unit-tests)
            set_tests_properties(webkit-notes.unit PROPERTIES LABELS "fast;unit")
        endif()
        set(appkit_support "${CMAKE_BINARY_DIR}/lib/liblogic_appkit_support.so")
        set(webkit_object "${CMAKE_CURRENT_BINARY_DIR}/webkit.o")
        set(keyboard_observer_object "${CMAKE_CURRENT_BINARY_DIR}/keyboard_observer.o")
        set(appkit_support_flags ${gnustep_support_flags} -DGNU_GUI_LIBRARY=1)
        add_custom_command(OUTPUT "${webkit_object}"
            COMMAND ${LOGIC_OBJC_CLANG} ${appkit_support_flags} -fobjc-arc
                -c "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/webkit.m" -o "${webkit_object}"
            DEPENDS src/appkit/gnustep/webkit.m src/appkit/gnustep/webkit_notes.h vendored_gnustep_gui
            VERBATIM)
        add_custom_command(OUTPUT "${keyboard_observer_object}"
            COMMAND ${LOGIC_OBJC_CLANG} ${appkit_support_flags} ${runtime_support_sanitizer}
                -c "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/keyboard_observer.m"
                -o "${keyboard_observer_object}"
            DEPENDS src/appkit/gnustep/keyboard_observer.m src/appkit/gnustep/support.h
                vendored_gnustep_gui
            VERBATIM)
        set(appkit_support_sources
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/coregraphics.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/events.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/imageio.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/keyboard_layout.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/nib.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/policy.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/quartz_composer.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/appkit/gnustep/quartz_core.m")
        add_custom_command(OUTPUT "${appkit_support}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
            COMMAND ${LOGIC_OBJC_CLANG} -shared ${appkit_support_flags}
                ${appkit_support_sources} "${webkit_object}" "${keyboard_observer_object}"
                "$<TARGET_FILE:logic_webkit_notes>"
                -L "${gnustep_prefix}/lib" -lgnustep-gui -lgnustep-base -lobjc -lX11
                "$<TARGET_FILE:LibXml2::LibXml2>"
                "-Wl,-rpath,${gnustep_prefix}/lib" -Wl,-soname,liblogic_appkit_support.so
                -o "${appkit_support}"
            DEPENDS ${appkit_support_sources} src/appkit/gnustep/support.h
                src/appkit/gnustep/imageio_format.h src/appkit/gnustep/webkit_notes.h
                "${webkit_object}" "${keyboard_observer_object}" logic_webkit_notes LibXml2::LibXml2
                vendored_gnustep_gui vendored_gnustep_back
            VERBATIM)
        add_custom_target(logic_appkit_support_build DEPENDS "${appkit_support}")
        add_library(logic_appkit_support SHARED IMPORTED GLOBAL)
        set_target_properties(logic_appkit_support PROPERTIES
            IMPORTED_LOCATION "${appkit_support}" IMPORTED_SONAME liblogic_appkit_support.so)
        add_dependencies(logic_appkit_support logic_appkit_support_build)
        find_package(X11 REQUIRED)
        target_sources(logic_runtime PRIVATE src/appkit/gnustep_appkit.cpp src/appkit/x11_input_idle.cpp)
        target_compile_definitions(logic_runtime PRIVATE LOGIC_GNUSTEP_GUI)
        target_link_libraries(logic_runtime
            PRIVATE logic_nib logic_gnustep_gui logic_appkit_support)
        if(TARGET X11::Xss)
            target_compile_definitions(logic_runtime PRIVATE LOGIC_HAVE_XSS)
            target_link_libraries(logic_runtime PRIVATE X11::Xss)
        endif()
    endif()
    add_executable(macho-run src/tools/macho_run/main.cpp)
    target_link_libraries(macho-run
        PRIVATE logic_warnings logic_options logic_runtime logic_logging)

    if(BUILD_TESTING)
        add_executable(gnustep-foundation-probe tests/integration/gnustep_foundation_probe.cpp)
        target_link_libraries(gnustep-foundation-probe
            PRIVATE logic_warnings logic_options GTest::gtest_main logic_gnustep_base)
        add_test(NAME foundation.probe COMMAND gnustep-foundation-probe)
        # See the suppression file: one upstream lock-order report, by module.
        set(gnustep_test_environment
            "TSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/tsan-gnustep.supp"
            "LSAN_OPTIONS=suppressions=${CMAKE_CURRENT_SOURCE_DIR}/tests/lsan-gnustep-back.supp:print_suppressions=0")
        set_tests_properties(foundation.probe PROPERTIES LABELS "integration"
            ENVIRONMENT "${gnustep_test_environment}")
        if(LOGIC_TEST_GUEST_INITIALIZERS)
            add_executable(objc-fixture-test tests/integration/objc_darwin_fixture.cpp)
            target_link_libraries(objc-fixture-test PRIVATE logic_warnings logic_options
                logic_runtime logic_objc GTest::gtest)
            add_test(NAME objc.fixture
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_objc_darwin_fixture.sh"
                    "$<TARGET_FILE:objc-fixture-test>" "${LOGIC_FIXTURE_CLANG}"
                    "${LOGIC_FIXTURE_LD64}")
            find_program(LOGIC_FIXTURE_OBJDUMP NAMES llvm-objdump-21 llvm-objdump)
            find_program(LOGIC_FIXTURE_NM NAMES llvm-nm-21 llvm-nm)
            if(LOGIC_FIXTURE_OBJDUMP AND LOGIC_FIXTURE_NM)
                add_test(NAME macho-inspector.dyld-info-oracle
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_dyld_info_oracle.sh"
                        "$<TARGET_FILE:macho-inspect>" "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}"
                        "${LOGIC_FIXTURE_PYTHON}" "${LOGIC_FIXTURE_OBJDUMP}")
                set_tests_properties(macho-inspector.dyld-info-oracle
                    PROPERTIES LABELS "integration" TIMEOUT 30
                    ENVIRONMENT "${gnustep_test_environment}")
            endif()
            add_test(NAME launch.fixture
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_launch_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
            add_test(NAME security.fixture
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_security_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            add_test(NAME service-management.fixture
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_service_management_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            add_test(NAME libsystem.dispatch
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_dispatch_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            add_test(NAME libsystem.os-log
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_os_log_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            add_test(NAME corefoundation.classes
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_core_foundation_classes_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            add_test(NAME corefoundation.preferences
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_cf_preferences_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            add_test(NAME corefoundation.bundle-info
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_cf_bundle_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
            add_test(NAME coredata.descriptors
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_core_data_descriptors_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            add_test(NAME coreservices.uti
                COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_core_services_uti_fixture.sh"
                    "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                    "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
            set_tests_properties(objc.fixture launch.fixture security.fixture service-management.fixture
                libsystem.dispatch libsystem.os-log corefoundation.classes corefoundation.preferences
                corefoundation.bundle-info coredata.descriptors coreservices.uti
                PROPERTIES LABELS "integration" TIMEOUT 60
                ENVIRONMENT "${gnustep_test_environment}")
            if(LOGIC_GNUSTEP_URLSESSION)
                add_test(NAME foundation.urlsession
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_urlsession_fixture.sh"
                        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
                set_tests_properties(foundation.urlsession PROPERTIES
                    LABELS "integration" TIMEOUT 60 ENVIRONMENT "${gnustep_test_environment}")
            endif()
            if(LOGIC_GNUSTEP_GUI)
                add_test(NAME appkit.webkit
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_webkit_fixture.sh"
                        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
                set_tests_properties(appkit.webkit PROPERTIES
                    LABELS "integration" TIMEOUT 60 SKIP_RETURN_CODE 77
                    ENVIRONMENT "${gnustep_test_environment}")
                add_test(NAME appkit.imageio
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_imageio_fixture.sh"
                        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
                set_tests_properties(appkit.imageio PROPERTIES
                    LABELS "integration" TIMEOUT 60 ENVIRONMENT "${gnustep_test_environment}")
                add_test(NAME appkit.carbon-layout
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_carbon_layout_fixture.sh"
                        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
                set_tests_properties(appkit.carbon-layout PROPERTIES
                    LABELS "integration" TIMEOUT 60 ENVIRONMENT "${gnustep_test_environment}")
                add_test(NAME appkit.keyboard-observer
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_keyboard_observer_fixture.sh"
                        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
                set_tests_properties(appkit.keyboard-observer PROPERTIES
                    LABELS "integration" TIMEOUT 60 SKIP_RETURN_CODE 77
                    ENVIRONMENT "${gnustep_test_environment}")
                add_test(NAME appkit.nib-application
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_nib_app_fixture.sh"
                        "$<TARGET_FILE:macho-run>"
                        "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
                set_tests_properties(appkit.nib-application PROPERTIES
                    LABELS "integration" TIMEOUT 60 SKIP_RETURN_CODE 77
                    ENVIRONMENT "${gnustep_test_environment}")
                add_test(NAME appkit.input-idle
                    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_input_idle_fixture.sh"
                        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "$<TARGET_EXISTS:X11::Xss>")
                set_tests_properties(appkit.input-idle PROPERTIES
                    LABELS "integration" TIMEOUT 60 ENVIRONMENT "${gnustep_test_environment}")
                if(X11_FOUND)
                    add_executable(x11-window-observer tests/integration/x11_window_observer.cpp)
                    target_link_libraries(x11-window-observer
                        PRIVATE logic_warnings logic_options X11::X11)
                    add_test(NAME appkit.window
                        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/run_appkit_window_fixture.sh"
                            "$<TARGET_FILE:macho-run>"
                            "$<TARGET_FILE:objc-fixture-test>"
                            "$<TARGET_FILE:x11-window-observer>"
                            "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
                    set_tests_properties(appkit.window PROPERTIES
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
