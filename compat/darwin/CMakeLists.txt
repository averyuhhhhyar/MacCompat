find_package(Threads REQUIRED)
add_library(logic_darwin assert.cpp formatted_output.cpp formatted_string.cpp integer_conversion.cpp io.cpp math.cpp process.cpp pthread.cpp rune_locale.cpp standard_stream.cpp statfs.cpp syslog.cpp)
add_library(MacCompat::darwin ALIAS logic_darwin)
target_include_directories(logic_darwin
    PUBLIC include
    PRIVATE "${PROJECT_SOURCE_DIR}/third_party/darling-libc")
target_link_libraries(logic_darwin PUBLIC MacCompat::utils PRIVATE logic_warnings logic_options Threads::Threads)

if(BUILD_TESTING)
    add_executable(darwin-io-unit-tests tests/darwin_io_test.cpp)
    target_link_libraries(darwin-io-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main)
    add_test(NAME darwin-io.unit COMMAND darwin-io-unit-tests)
    set_tests_properties(darwin-io.unit PROPERTIES LABELS "fast;unit")

    add_executable(darwin-format-unit-tests tests/darwin_format_test.cpp)
    target_link_libraries(darwin-format-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main)
    target_link_options(darwin-format-unit-tests PRIVATE "LINKER:--wrap=malloc" "LINKER:--wrap=realloc")
    add_test(NAME darwin-format.unit COMMAND darwin-format-unit-tests)
    set_tests_properties(darwin-format.unit PROPERTIES LABELS "fast;unit")

    add_executable(darwin-integer-unit-tests tests/integer_conversion_test.cpp)
    target_link_libraries(darwin-integer-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main)
    add_test(NAME darwin-integer.unit COMMAND darwin-integer-unit-tests)
    set_tests_properties(darwin-integer.unit PROPERTIES LABELS "fast;unit")
endif()
