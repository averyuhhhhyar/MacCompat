add_test(NAME appkit.tab-header
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/run.sh"
        "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
        "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
set_tests_properties(appkit.tab-header PROPERTIES LABELS "integration"
    ENVIRONMENT "${gnustep_test_environment}" TIMEOUT 30 SKIP_RETURN_CODE 77)
