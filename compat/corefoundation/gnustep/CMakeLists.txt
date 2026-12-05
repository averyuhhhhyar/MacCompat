include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")

set(corefoundation_headers
    include/logic_compat/corefoundation/cf_bundle.h
    include/logic_compat/corefoundation/cf_preferences.h)
add_gnustep_arc_library(logic_corefoundation "cf_bundle.m;cf_preferences.m"
    "${corefoundation_headers}" "")
add_library(MacCompat::corefoundation ALIAS logic_corefoundation)

if(BUILD_TESTING)
    add_executable(corefoundation-gnustep-unit-tests tests/corefoundation_test.cpp)
    target_link_libraries(corefoundation-gnustep-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::corefoundation GTest::gtest_main)
    add_test(NAME corefoundation.gnustep-unit COMMAND corefoundation-gnustep-unit-tests)
    set_tests_properties(corefoundation.gnustep-unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
