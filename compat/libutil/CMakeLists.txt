add_library(logic_libutil expand_number.cpp)
add_library(MacCompat::libutil ALIAS logic_libutil)
target_include_directories(logic_libutil PUBLIC include)
target_link_libraries(logic_libutil PRIVATE logic_warnings logic_options MacCompat::darwin)

if(BUILD_TESTING)
    add_executable(libutil-unit-tests tests/expand_number_test.cpp)
    target_link_libraries(libutil-unit-tests PRIVATE logic_warnings logic_options
        MacCompat::libutil MacCompat::darwin GTest::gtest_main)
    add_test(NAME libutil.unit COMMAND libutil-unit-tests)
    set_tests_properties(libutil.unit PROPERTIES LABELS "fast;unit")
endif()
