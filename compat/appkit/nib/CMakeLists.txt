add_library(logic_nib nib_archive.cpp)
add_library(MacCompat::nib ALIAS logic_nib)
target_include_directories(logic_nib PUBLIC include)
target_link_libraries(logic_nib PRIVATE logic_warnings logic_options MacCompat::utils)

if(BUILD_TESTING)
    add_executable(nib-archive-unit-tests tests/nib_archive_test.cpp)
    target_include_directories(nib-archive-unit-tests PRIVATE "${PROJECT_SOURCE_DIR}/tests/support")
    target_link_libraries(nib-archive-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::nib GTest::gtest_main)
    add_test(NAME nib-archive.unit COMMAND nib-archive-unit-tests)
    set_tests_properties(nib-archive.unit PROPERTIES LABELS "fast;unit")
endif()
