add_library(logic_service_management service_management_image.cpp)
add_library(MacCompat::service_management ALIAS logic_service_management)
target_include_directories(logic_service_management PUBLIC include)
target_link_libraries(logic_service_management PUBLIC MacCompat::macho_host
    PRIVATE logic_warnings logic_options MacCompat::objc_host)

if(BUILD_TESTING)
    add_executable(service-management-unit-tests tests/service_management_test.cpp)
    target_link_libraries(service-management-unit-tests PRIVATE logic_warnings logic_options
        MacCompat::service_management MacCompat::objc_host GTest::gtest_main)
    add_test(NAME service-management.unit COMMAND service-management-unit-tests)
    set_tests_properties(service-management.unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
