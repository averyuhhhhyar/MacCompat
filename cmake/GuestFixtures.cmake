if(BUILD_TESTING AND LOGIC_TEST_GUEST_INITIALIZERS)
    find_program(LOGIC_FIXTURE_CLANG NAMES clang-21 clang REQUIRED)
    find_program(LOGIC_FIXTURE_LD64 NAMES ld64.lld-21 ld64.lld REQUIRED)
    find_program(LOGIC_FIXTURE_PYTHON NAMES python3 REQUIRED)
endif()

if(BUILD_TESTING AND LOGIC_GNUSTEP)
    # The suppressions cover the recorded upstream lock-order and font-cache issues.
    set(gnustep_test_environment
        "TSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/tsan-gnustep.supp"
        "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/lsan-gnustep-back.supp:print_suppressions=0")
endif()
