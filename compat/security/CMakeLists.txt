add_library(logic_security security_image.cpp)
add_library(MacCompat::security ALIAS logic_security)
target_include_directories(logic_security PUBLIC include)
target_link_libraries(logic_security PUBLIC MacCompat::macho_host
    PRIVATE logic_warnings logic_options MacCompat::objc_host)

if(BUILD_TESTING)
    add_executable(security-unit-tests tests/security_test.cpp)
    target_link_libraries(security-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::security GTest::gtest_main)
    add_test(NAME security.unit COMMAND security-unit-tests)
    set_tests_properties(security.unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
