add_executable(objc-foreign-isa-tests foreign_isa.cpp)
target_link_libraries(objc-foreign-isa-tests PRIVATE MacCompat::objc_host logic_options
    logic_warnings GTest::gtest_main Threads::Threads)
add_test(NAME objc.foreign-isa COMMAND objc-foreign-isa-tests)
set_tests_properties(objc.foreign-isa PROPERTIES LABELS "integration" TIMEOUT 30
    ENVIRONMENT "${gnustep_test_environment}")
