add_library(logic_bundle bundle.cpp)
add_library(MacCompat::bundle ALIAS logic_bundle)
target_include_directories(logic_bundle PUBLIC include)
target_link_libraries(logic_bundle PRIVATE logic_warnings logic_options)

if(BUILD_TESTING)
    add_executable(bundle-metadata-unit-tests tests/bundle_test.cpp)
    target_link_libraries(bundle-metadata-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::bundle GTest::gtest_main)
    add_test(NAME bundle-metadata.unit COMMAND bundle-metadata-unit-tests)
    set_tests_properties(bundle-metadata.unit PROPERTIES LABELS "fast;unit")
endif()
