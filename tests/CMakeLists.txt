# Tests here exercise multiple modules together. Each module owns its unit tests.
if(LOGIC_TEST_GUEST_INITIALIZERS)
    add_executable(macho-initializer-fixture-test integration/macho_initializer_fixture.cpp
        integration/macho_compact_exception_fixture.cpp)
    target_link_libraries(macho-initializer-fixture-test
        PRIVATE logic_warnings logic_options MacCompat::macho GTest::gtest_main)
    add_test(NAME macho-initializer.fixture
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/run_macho_initializer_fixture.sh"
            "$<TARGET_FILE:macho-initializer-fixture-test>" "${LOGIC_FIXTURE_CLANG}"
            "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
    set_tests_properties(macho-initializer.fixture PROPERTIES LABELS "integration" TIMEOUT 30)
endif()

if(NOT LOGIC_GNUSTEP OR NOT LOGIC_TEST_GUEST_INITIALIZERS)
    return()
endif()

add_executable(objc-fixture-test integration/objc_darwin_fixture.cpp)
target_link_libraries(objc-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime MacCompat::objc GTest::gtest)
add_test(NAME objc.fixture
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/run_objc_darwin_fixture.sh"
        "$<TARGET_FILE:objc-fixture-test>" "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
set_tests_properties(objc.fixture PROPERTIES LABELS "integration" TIMEOUT 60
    ENVIRONMENT "${gnustep_test_environment}")

find_program(LOGIC_FIXTURE_OBJDUMP NAMES llvm-objdump-21 llvm-objdump)
find_program(LOGIC_FIXTURE_NM NAMES llvm-nm-21 llvm-nm)
if(LOGIC_FIXTURE_NM)
    add_test(NAME libcxx.wstring
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/libcxx-wstring/run.sh"
            "$<TARGET_FILE:macho-run>" "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_NM}")
    set_tests_properties(libcxx.wstring PROPERTIES LABELS "integration;compatibility" TIMEOUT 60
        SKIP_RETURN_CODE 77 ENVIRONMENT "${gnustep_test_environment}")
endif()
if(LOGIC_FIXTURE_OBJDUMP AND LOGIC_FIXTURE_NM)
    add_test(NAME macho-inspector.dyld-info-oracle
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/run_dyld_info_oracle.sh"
            "$<TARGET_FILE:macho-inspect>" "$<TARGET_FILE:objc-fixture-test>"
            "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}"
            "${LOGIC_FIXTURE_PYTHON}" "${LOGIC_FIXTURE_OBJDUMP}")
    set_tests_properties(macho-inspector.dyld-info-oracle PROPERTIES LABELS "integration"
        TIMEOUT 30 ENVIRONMENT "${gnustep_test_environment}")
endif()

function(add_runtime_fixture name script)
    add_test(NAME "${name}"
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${script}"
            "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
            "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" ${ARGN})
    set_tests_properties("${name}" PROPERTIES LABELS "integration" TIMEOUT 60
        ENVIRONMENT "${gnustep_test_environment}")
endfunction()

add_executable(random-buffer-fixture-test fixtures/random-buffer/fixture_test.cpp)
target_link_libraries(random-buffer-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main)
add_runtime_fixture(libsystem.random-buffer random-buffer/run.sh "$<TARGET_FILE:random-buffer-fixture-test>")

add_executable(string-operations-fixture-test fixtures/string-operations/fixture_test.cpp)
target_link_libraries(string-operations-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main)
add_runtime_fixture(libsystem.string-operations string-operations/run.sh
    "$<TARGET_FILE:string-operations-fixture-test>")

add_executable(pattern-fill-fixture-test fixtures/pattern-fill/fixture_test.cpp)
target_link_libraries(pattern-fill-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main)
add_runtime_fixture(libsystem.pattern-fill pattern-fill/run.sh guest.c "$<TARGET_FILE:pattern-fill-fixture-test>")
add_runtime_fixture(libsystem.memory-primitives pattern-fill/run.sh memory.c)
add_runtime_fixture(libsystem.wide-memory pattern-fill/run.sh wide_memory.cpp)
add_runtime_fixture(libsystem.unapproved-forwards libsystem-forwards/reject.sh)

add_executable(intel-tlv-fixture-test fixtures/intel-tlv/fixture_test.cpp)
find_package(Threads REQUIRED)
target_link_libraries(intel-tlv-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main Threads::Threads)
add_test(NAME launch.intel-tlv
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/intel-tlv/run.sh"
        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:intel-tlv-fixture-test>"
        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
set_tests_properties(launch.intel-tlv PROPERTIES LABELS "integration" TIMEOUT 60
    ENVIRONMENT "${gnustep_test_environment}")

add_executable(pthread-cond-fixture-test fixtures/pthread-cond/fixture_test.cpp)
target_link_libraries(pthread-cond-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main Threads::Threads)
add_test(NAME libsystem.pthread-cond
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/pthread-cond/run.sh"
        "$<TARGET_FILE:pthread-cond-fixture-test>" "$<TARGET_FILE:objc-fixture-test>"
        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
set_tests_properties(libsystem.pthread-cond PROPERTIES LABELS "integration" TIMEOUT 60
    ENVIRONMENT "${gnustep_test_environment}")

add_executable(pthread-key-fixture-test fixtures/pthread-key/fixture_test.cpp)
target_link_libraries(pthread-key-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main Threads::Threads)
add_test(NAME libsystem.pthread-key
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/pthread-key/run.sh"
        "$<TARGET_FILE:pthread-key-fixture-test>" "$<TARGET_FILE:objc-fixture-test>"
        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
set_tests_properties(libsystem.pthread-key PROPERTIES LABELS "integration" TIMEOUT 60
    ENVIRONMENT "${gnustep_test_environment}")

add_executable(pthread-identity-unavailable ../tools/macho-run/main.cpp
    fixtures/pthread-identity-capability/unavailable.cpp)
target_link_libraries(pthread-identity-unavailable PRIVATE logic_warnings logic_options
    MacCompat::runtime MacCompat::bundle MacCompat::logging)
target_link_options(pthread-identity-unavailable PRIVATE
    "LINKER:--wrap=prctl" "LINKER:--wrap=gnu_get_libc_version")
add_executable(pthread-identity-capability-probe fixtures/pthread-identity-capability/probe.c)
target_link_libraries(pthread-identity-capability-probe PRIVATE logic_warnings logic_options)
add_runtime_fixture(libsystem.pthread-identity-capability pthread-identity-capability/run.sh
    "$<TARGET_FILE:pthread-identity-unavailable>" "$<TARGET_FILE:pthread-identity-capability-probe>")
add_subdirectory(fixtures/swift-tsd)
add_executable(unfair-lock-fixture-test fixtures/unfair-lock/fixture_test.cpp)
target_link_libraries(unfair-lock-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main Threads::Threads)
add_test(NAME libsystem.unfair-lock
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/unfair-lock/run.sh"
        "$<TARGET_FILE:unfair-lock-fixture-test>" "$<TARGET_FILE:objc-fixture-test>"
        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
set_tests_properties(libsystem.unfair-lock PROPERTIES LABELS "integration" TIMEOUT 60
    ENVIRONMENT "${gnustep_test_environment}")

add_executable(libm-exports-test fixtures/libm/exports_test.cpp)
target_link_libraries(libm-exports-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main)
add_test(NAME libsystem.math-exports COMMAND libm-exports-test)
set_tests_properties(libsystem.math-exports PROPERTIES LABELS "integration" TIMEOUT 60
    ENVIRONMENT "${gnustep_test_environment}")

add_executable(process-vars-fixture-test fixtures/process-vars/fixture_test.cpp)
target_link_libraries(process-vars-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main)
add_runtime_fixture(libsystem.process-vars process-vars/run.sh "$<TARGET_FILE:process-vars-fixture-test>")

add_executable(timezone-fixture-test fixtures/timezone/fixture_test.cpp)
target_link_libraries(timezone-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main Threads::Threads)
add_runtime_fixture(libsystem.timezone timezone/run.sh "$<TARGET_FILE:timezone-fixture-test>")

add_executable(image-queries-fixture-test fixtures/image-queries/fixture_test.cpp)
target_link_libraries(image-queries-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main)
add_runtime_fixture(libsystem.image-queries image-queries/run.sh "$<TARGET_FILE:image-queries-fixture-test>")
add_executable(image-notifications-fixture-test fixtures/image-notifications/fixture_test.cpp)
target_link_libraries(image-notifications-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime MacCompat::objc GTest::gtest_main Threads::Threads)
add_runtime_fixture(objc.image-notifications image-notifications/run.sh "$<TARGET_FILE:image-notifications-fixture-test>")

add_runtime_fixture(launch.fixture run_launch_fixture.sh "${LOGIC_FIXTURE_PYTHON}")
add_runtime_fixture(apple-archive.file-stream apple-archive/run.sh)
add_runtime_fixture(libutil.expand-number libutil/run.sh "${LOGIC_FIXTURE_PYTHON}")
if(SQLite3_FOUND)
    add_runtime_fixture(sqlite.statement-lifecycle sqlite/run.sh "${SQLite3_INCLUDE_DIRS}")
endif()
add_runtime_fixture(gameplaykit.rtree gameplaykit/run.sh)
add_runtime_fixture(gameplaykit.rtree-model gameplaykit/run.sh m)
add_runtime_fixture(foundation.item-provider-data item-provider/run.sh)
add_runtime_fixture(itunes-library.music-folder itunes-library/run.sh)
add_runtime_fixture(launch.reexport run_reexport_fixture.sh "${LOGIC_FIXTURE_PYTHON}")
add_runtime_fixture(launch.reexport-cycle reexport-cycle/run.sh)
add_runtime_fixture(runtime.bzip2 bzip2/run.sh "$<TARGET_PROPERTY:logic_runtime,LOGIC_HAVE_BZIP2>")
add_runtime_fixture(launch.intel-tlv-layout intel-tlv-negative/test.sh "${LOGIC_FIXTURE_PYTHON}")
if(LOGIC_FIXTURE_OBJDUMP)
    add_runtime_fixture(launch.weak-definition run_weak_definition_fixture.sh "${LOGIC_FIXTURE_OBJDUMP}")
    add_runtime_fixture(launch.chained-weak-lookup run_chained_weak_lookup_fixture.sh
        "${LOGIC_FIXTURE_OBJDUMP}")
    add_runtime_fixture(launch.lazy-missing lazy-missing/run.sh "${LOGIC_FIXTURE_OBJDUMP}")
    add_runtime_fixture(launch.weak-import weak-import/run.sh "${LOGIC_FIXTURE_OBJDUMP}")
    add_runtime_fixture(launch.export-prefix export-prefix/run.sh "${LOGIC_FIXTURE_OBJDUMP}"
        "${LOGIC_FIXTURE_PYTHON}" "$<TARGET_FILE:macho-inspect>")
    add_runtime_fixture(libsystem.math libm/run.sh "${LOGIC_FIXTURE_OBJDUMP}")
endif()
add_executable(unwind-context-fixture-test integration/macho_unwind_context_fixture.cpp)
target_link_libraries(unwind-context-fixture-test PRIVATE logic_warnings logic_options MacCompat::runtime)
add_executable(unwind-install-fixture-test integration/macho_unwind_install_fixture.cpp)
target_link_libraries(unwind-install-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime MacCompat::elf)
add_runtime_fixture(objc.compact-exception run_compact_exception_fixture.sh
    "$<TARGET_FILE:unwind-context-fixture-test>" "$<TARGET_FILE:unwind-install-fixture-test>")
add_runtime_fixture(objc.typed-exception typed-exception/run.sh "$<TARGET_FILE:macho-inspect>")
add_runtime_fixture(objc.root-autorelease root-autorelease/run.sh "$<TARGET_FILE:logic_gnustep_objc>")
add_executable(ivar-ownership-fixture-test fixtures/ivar-ownership/fixture_test.cpp)
target_link_libraries(ivar-ownership-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime MacCompat::objc MacCompat::objc_host GTest::gtest_main)
add_runtime_fixture(objc.ivar-ownership ivar-ownership/run.sh "$<TARGET_FILE:ivar-ownership-fixture-test>"
    "$<BOOL:${LOGIC_GNUSTEP_GUI}>")
add_runtime_fixture(libsystem.file-status file-status/run.sh "${LOGIC_FIXTURE_PYTHON}")
add_runtime_fixture(libsystem.statfs run_statfs_fixture.sh "${LOGIC_FIXTURE_PYTHON}")
add_executable(darwin-vm-fixture-test fixtures/darwin-vm/observer.cpp)
target_link_libraries(darwin-vm-fixture-test PRIVATE logic_warnings logic_options MacCompat::runtime GTest::gtest_main)
target_link_options(darwin-vm-fixture-test PRIVATE "LINKER:--wrap=mmap")
add_runtime_fixture(libsystem.mmap darwin-vm/run.sh "$<TARGET_FILE:darwin-vm-fixture-test>")
add_runtime_fixture(libsystem.stderr run_stderr_fixture.sh)
add_runtime_fixture(libsystem.formatted-output formatted-output/run.sh)
add_runtime_fixture(libsystem.stdout stdout/run.sh "${LOGIC_FIXTURE_PYTHON}")
add_executable(syslog-capture ../tools/macho-run/main.cpp fixtures/syslog/capture.c)
target_link_libraries(syslog-capture PRIVATE logic_warnings logic_options MacCompat::runtime
    MacCompat::bundle MacCompat::logging)
target_link_options(syslog-capture PRIVATE "LINKER:--wrap=sendmsg" "LINKER:--wrap=connect")
add_runtime_fixture(libsystem.syslog syslog/run.sh "$<TARGET_FILE:syslog-capture>")
add_runtime_fixture(libsystem.cxa-atexit cxa-atexit/run.sh)
add_runtime_fixture(libsystem.dlopen-noload dlopen-noload/run.sh)
add_runtime_fixture(libsystem.rune-locale run_rune_locale_fixture.sh)
add_runtime_fixture(libsystem.integer-conversion integer-conversion/run.sh)
add_runtime_fixture(libsystem.numeric-locale numeric-locale/run.sh)
add_runtime_fixture(libsystem.ctype-locale ctype-locale/run.sh)
add_runtime_fixture(security.fixture run_security_fixture.sh)
add_runtime_fixture(service-management.fixture run_service_management_fixture.sh)
add_runtime_fixture(libsystem.dispatch run_dispatch_fixture.sh)
add_runtime_fixture(libsystem.os-log run_os_log_fixture.sh)
add_runtime_fixture(corefoundation.classes run_core_foundation_classes_fixture.sh
    "$<TARGET_FILE:macho-inspect>")
add_runtime_fixture(corefoundation.preferences run_cf_preferences_fixture.sh)
add_runtime_fixture(corefoundation.bundle-info run_cf_bundle_fixture.sh "${LOGIC_FIXTURE_PYTHON}")
add_runtime_fixture(coredata.descriptors run_core_data_descriptors_fixture.sh)
add_runtime_fixture(coreservices.uti run_core_services_uti_fixture.sh)
set(LOGIC_FIXTURE_SWIFT_STDLIB "" CACHE PATH
    "Directory containing Darwin Swift standard-library module interfaces for the SwiftUI guest fixture")
if(LOGIC_FIXTURE_SWIFT_STDLIB)
    find_program(LOGIC_FIXTURE_SWIFT_FRONTEND NAMES swift-frontend REQUIRED)
    add_runtime_fixture(swiftui.unitpoint-center swiftui-unitpoint/test.sh
        "$<TARGET_FILE:macho-inspect>" "${LOGIC_FIXTURE_SWIFT_FRONTEND}"
        "${LOGIC_FIXTURE_SWIFT_STDLIB}")
endif()
if(LOGIC_GNUSTEP_URLSESSION)
    add_runtime_fixture(foundation.urlsession run_urlsession_fixture.sh "${LOGIC_FIXTURE_PYTHON}")
endif()

if(LOGIC_GNUSTEP_GUI)
    add_runtime_fixture(appkit.application-icon run_application_icon_fixture.sh
        "${LOGIC_FIXTURE_PYTHON}")
    add_runtime_fixture(appkit.webkit run_webkit_fixture.sh)
    add_runtime_fixture(appkit.imageio run_imageio_fixture.sh "${LOGIC_FIXTURE_PYTHON}")
    add_runtime_fixture(appkit.carbon-layout run_carbon_layout_fixture.sh)
    add_runtime_fixture(appkit.keyboard-observer run_keyboard_observer_fixture.sh
        "${LOGIC_FIXTURE_PYTHON}")
    add_runtime_fixture(appkit.nib-application run_nib_app_fixture.sh)
    add_runtime_fixture(appkit.input-idle run_input_idle_fixture.sh
        "$<TARGET_PROPERTY:logic_x11_input_idle,LOGIC_HAVE_XSS>")

    find_package(X11 REQUIRED)
    add_executable(x11-window-observer integration/x11_window_observer.cpp)
    target_link_libraries(x11-window-observer PRIVATE logic_warnings logic_options X11::X11)
    add_runtime_fixture(appkit.hello-app hello-app/test.sh "$<TARGET_FILE:x11-window-observer>")
    add_test(NAME appkit.window
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/run_appkit_window_fixture.sh"
            "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
            "$<TARGET_FILE:x11-window-observer>" "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
    set_tests_properties(appkit.window PROPERTIES LABELS "integration" TIMEOUT 60
        ENVIRONMENT "${gnustep_test_environment}")
    set_tests_properties(appkit.hello-app appkit.application-icon appkit.webkit appkit.keyboard-observer
        appkit.nib-application appkit.window PROPERTIES SKIP_RETURN_CODE 77)
endif()

set(fixture_list "${CMAKE_CURRENT_BINARY_DIR}/registered-fixtures.txt")
add_runtime_fixture(libsystem.properties libsystem-properties/run.sh "${LOGIC_FIXTURE_PYTHON}" "${fixture_list}")
get_directory_property(registered_fixtures TESTS)
get_directory_property(swift_tsd_fixtures DIRECTORY fixtures/swift-tsd TESTS)
list(APPEND registered_fixtures ${swift_tsd_fixtures})
file(GENERATE OUTPUT "${fixture_list}" CONTENT "$<JOIN:${registered_fixtures},\n>\n")
