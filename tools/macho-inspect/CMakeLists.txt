add_executable(macho-inspect main.cpp)
target_link_libraries(macho-inspect PRIVATE
    logic_warnings logic_options MacCompat::macho MacCompat::logging MacCompat::host)

if(BUILD_TESTING)
    add_executable(macho-inspector-cli-smoke tests/cli_smoke.cpp)
    target_link_libraries(macho-inspector-cli-smoke
        PRIVATE logic_warnings logic_options GTest::gtest_main)
    add_dependencies(macho-inspector-cli-smoke macho-inspect)
    add_test(NAME macho-inspector.cli-smoke COMMAND macho-inspector-cli-smoke
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:macho-inspect>")
    set_tests_properties(macho-inspector.cli-smoke PROPERTIES LABELS "integration")
endif()
