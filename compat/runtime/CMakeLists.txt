add_library(logic_runtime exit_handlers.cpp gnustep_images.cpp guest_mappings.cpp image_queries.cpp launch.cpp libsystem_forwards.cpp
    process_vars.cpp pthread_keys.cpp unfair_lock.cpp timezone.cpp timezone_rules.c)
add_library(MacCompat::runtime ALIAS logic_runtime)
target_include_directories(logic_runtime PUBLIC include)
target_include_directories(logic_runtime SYSTEM PRIVATE
    "$<$<COMPILE_LANGUAGE:C>:${PROJECT_SOURCE_DIR}/third_party/gnustep-base/Source>")
target_link_libraries(logic_runtime
    PUBLIC MacCompat::macho
    PRIVATE logic_warnings logic_options MacCompat::apple_archive MacCompat::application_services
        MacCompat::bundle MacCompat::cf_encoding
        MacCompat::coredata MacCompat::corefoundation MacCompat::darwin MacCompat::dispatch MacCompat::elf
        MacCompat::gameplaykit MacCompat::item_provider MacCompat::itunes_library
        MacCompat::libutil MacCompat::logging MacCompat::objc MacCompat::objc_host
        MacCompat::os_log MacCompat::security MacCompat::service_management MacCompat::swiftui)
if(SQLite3_FOUND)
    target_compile_definitions(logic_runtime PRIVATE LOGIC_HOST_SQLITE3)
    target_link_libraries(logic_runtime PRIVATE SQLite::SQLite3)
endif()
if(LOGIC_GNUSTEP_GUI)
    target_compile_definitions(logic_runtime PRIVATE LOGIC_GNUSTEP_GUI)
    target_link_libraries(logic_runtime PRIVATE MacCompat::appkit logic_gnustep_gui)
endif()

# A disabled lookup leaves an enclosing project's result untouched.
set(BZip2_FOUND FALSE)
find_package(BZip2 1.0.8 QUIET MODULE)
set_property(TARGET logic_runtime PROPERTY LOGIC_HAVE_BZIP2 0)
# FindBZip2 can retain paths in the cache after a development package is removed.
if(BZip2_FOUND AND TARGET BZip2::BZip2 AND EXISTS "${BZIP2_INCLUDE_DIR}/bzlib.h"
        AND (NOT BZIP2_LIBRARY_RELEASE OR EXISTS "${BZIP2_LIBRARY_RELEASE}")
        AND (NOT BZIP2_LIBRARY_DEBUG OR EXISTS "${BZIP2_LIBRARY_DEBUG}"))
    target_link_libraries(logic_runtime PRIVATE BZip2::BZip2)
    set_property(SOURCE gnustep_images.cpp APPEND PROPERTY COMPILE_DEFINITIONS LOGIC_HAVE_BZIP2)
    set_property(TARGET logic_runtime PROPERTY LOGIC_HAVE_BZIP2 1)
    if(BUILD_TESTING)
        add_executable(runtime-bzip2-unit-tests tests/bzip2_image_test.cpp)
        target_link_libraries(runtime-bzip2-unit-tests PRIVATE logic_warnings logic_options
            MacCompat::runtime BZip2::BZip2 GTest::gtest_main)
        add_test(NAME runtime.bzip2-exports COMMAND runtime-bzip2-unit-tests)
        set_tests_properties(runtime.bzip2-exports PROPERTIES LABELS "fast;unit" TIMEOUT 30
            ENVIRONMENT "${gnustep_test_environment}")
    endif()
endif()

if(BUILD_TESTING)
    add_executable(libsystem-forwards-tests tests/libsystem_forwards_test.cpp)
    target_link_libraries(libsystem-forwards-tests PRIVATE logic_warnings logic_options
        MacCompat::runtime GTest::gtest_main)
    add_test(NAME runtime.libsystem-forwards COMMAND libsystem-forwards-tests)
    set_tests_properties(runtime.libsystem-forwards PROPERTIES LABELS "fast;unit")

    find_package(Threads REQUIRED)
    add_executable(runtime-exit-unit-tests tests/exit_handlers_test.cpp)
    target_link_libraries(runtime-exit-unit-tests PRIVATE logic_warnings logic_options
        MacCompat::runtime GTest::gtest_main Threads::Threads)
    add_test(NAME runtime.exit-handlers COMMAND runtime-exit-unit-tests)
    set_tests_properties(runtime.exit-handlers PROPERTIES LABELS "fast;unit" TIMEOUT 30)

    add_executable(runtime-pthread-identity-tests tests/pthread_identity_test.cpp)
    target_link_libraries(runtime-pthread-identity-tests PRIVATE logic_warnings logic_options
        MacCompat::runtime GTest::gtest Threads::Threads)
    add_test(NAME runtime.pthread-identity COMMAND runtime-pthread-identity-tests)
    set_tests_properties(runtime.pthread-identity PROPERTIES LABELS "fast;unit" TIMEOUT 30)
    add_test(NAME runtime.pthread-identity-ancestor-procfs
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/pthread_identity_pidns.sh"
        $<TARGET_FILE:runtime-pthread-identity-tests>)
    set_tests_properties(runtime.pthread-identity-ancestor-procfs PROPERTIES
        LABELS "integration" SKIP_RETURN_CODE 77 TIMEOUT 30)
endif()
