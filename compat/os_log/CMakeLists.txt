add_library(logic_os_log os_log_image.cpp)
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
