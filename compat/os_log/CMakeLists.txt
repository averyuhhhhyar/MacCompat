include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
set(default_log_object "${CMAKE_CURRENT_BINARY_DIR}/default_log.o")
add_custom_command(OUTPUT "${default_log_object}"
    COMMAND ${LOGIC_OBJC_CLANGXX} -std=c++23 ${gnustep_support_flags} ${gnustep_support_sanitizer}
        -MD -MF "${default_log_object}.d"
        -c "${CMAKE_CURRENT_SOURCE_DIR}/default_log.mm" -o "${default_log_object}"
    DEPENDS default_log.mm vendored_gnustep_base
    DEPFILE "${default_log_object}.d"
    VERBATIM)
add_library(logic_os_log os_log_image.cpp "${default_log_object}")
add_library(MacCompat::os_log ALIAS logic_os_log)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
target_include_directories(logic_os_log PUBLIC include)
target_link_libraries(logic_os_log PUBLIC MacCompat::macho_host
    PRIVATE logic_warnings logic_options MacCompat::logging MacCompat::objc_host OpenSSL::Crypto)

if(BUILD_TESTING)
    add_executable(os-log-unit-tests tests/exports_test.cpp)
    target_link_libraries(os-log-unit-tests PRIVATE logic_warnings logic_options
        MacCompat::os_log MacCompat::objc_host MacCompat::logging GTest::gtest_main)
    add_test(NAME os-log.unit COMMAND os-log-unit-tests)
    set_tests_properties(os-log.unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
