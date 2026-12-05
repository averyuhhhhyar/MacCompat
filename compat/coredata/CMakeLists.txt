include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")

add_gnustep_arc_library(logic_coredata core_data_descriptors.m
    include/logic_compat/coredata/descriptors.h "")
add_library(MacCompat::coredata ALIAS logic_coredata)

if(BUILD_TESTING)
    add_executable(coredata-unit-tests tests/descriptors_test.cpp)
    target_link_libraries(coredata-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::coredata MacCompat::objc_host GTest::gtest_main)
    add_test(NAME coredata.unit COMMAND coredata-unit-tests)
    set_tests_properties(coredata.unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
