add_executable(swift-tsd-fixture-test fixture_test.cpp)
target_link_libraries(swift-tsd-fixture-test PRIVATE logic_warnings logic_options
    MacCompat::runtime GTest::gtest_main Threads::Threads)
add_test(NAME libsystem.swift-tsd
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/run.sh"
        "$<TARGET_FILE:swift-tsd-fixture-test>" "$<TARGET_FILE:objc-fixture-test>"
        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}")
set_tests_properties(libsystem.swift-tsd PROPERTIES LABELS "integration" TIMEOUT 60
    ENVIRONMENT "${gnustep_test_environment}")
