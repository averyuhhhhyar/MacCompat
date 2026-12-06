add_library(logic_utils INTERFACE)
add_library(MacCompat::utils ALIAS logic_utils)
add_library(MacCompat::types ALIAS logic_utils)
add_library(logic_types ALIAS logic_utils)
target_include_directories(logic_utils INTERFACE include)

if(BUILD_TESTING)
    add_executable(utils-unit-tests tests/byte_range_test.cpp tests/decode_integer_test.cpp)
    target_link_libraries(utils-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::utils GTest::gtest_main)
    add_test(NAME utils.unit COMMAND utils-unit-tests)
    set_tests_properties(utils.unit PROPERTIES LABELS "fast;unit")
endif()
