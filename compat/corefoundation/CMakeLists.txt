add_library(logic_cf_encoding cf_string_encoding.cpp)
add_library(MacCompat::cf_encoding ALIAS logic_cf_encoding)
target_include_directories(logic_cf_encoding PUBLIC include)
target_link_libraries(logic_cf_encoding PRIVATE logic_warnings logic_options)

if(BUILD_TESTING)
    add_executable(cf-string-encoding-unit-tests tests/cf_string_encoding_test.cpp)
    target_link_libraries(cf-string-encoding-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::cf_encoding GTest::gtest_main)
    add_test(NAME cf-string-encoding.unit COMMAND cf-string-encoding-unit-tests)
    set_tests_properties(cf-string-encoding.unit PROPERTIES LABELS "fast;unit")
endif()

if(LOGIC_GNUSTEP)
    add_subdirectory(gnustep)
endif()
