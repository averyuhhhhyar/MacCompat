add_library(logic_application_services application_services_image.cpp)
add_library(MacCompat::application_services ALIAS logic_application_services)
target_include_directories(logic_application_services PUBLIC include)
target_link_libraries(logic_application_services PUBLIC MacCompat::macho_host
    PRIVATE logic_warnings logic_options MacCompat::darwin MacCompat::objc_host)

if(BUILD_TESTING)
    add_executable(application-services-unit-tests tests/image_test.cpp)
    target_link_libraries(application-services-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::application_services GTest::gtest_main)
    add_test(NAME application-services.unit COMMAND application-services-unit-tests)
    set_tests_properties(application-services.unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
