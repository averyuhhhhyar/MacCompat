add_library(logic_runtime exit_handlers.cpp gnustep_images.cpp launch.cpp libsystem_forwards.cpp pthread_keys.cpp)
add_library(MacCompat::runtime ALIAS logic_runtime)
target_include_directories(logic_runtime PUBLIC include)
target_link_libraries(logic_runtime
    PUBLIC MacCompat::macho
    PRIVATE logic_warnings logic_options MacCompat::apple_archive MacCompat::application_services
        MacCompat::bundle MacCompat::cf_encoding
        MacCompat::coredata MacCompat::corefoundation MacCompat::darwin MacCompat::dispatch MacCompat::elf
        MacCompat::gameplaykit MacCompat::item_provider MacCompat::itunes_library
        MacCompat::logging MacCompat::objc MacCompat::objc_host
        MacCompat::os_log MacCompat::security MacCompat::service_management MacCompat::swiftui)
if(LOGIC_GNUSTEP_GUI)
    target_compile_definitions(logic_runtime PRIVATE LOGIC_GNUSTEP_GUI)
    target_link_libraries(logic_runtime PRIVATE MacCompat::appkit logic_gnustep_gui)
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
