find_package(Threads REQUIRED)
add_library(logic_darwin assert.cpp file_status.cpp formatted_output.cpp formatted_string.cpp io.cpp math.cpp memory.cpp process.cpp pthread.cpp rune_locale.cpp standard_stream.cpp statfs.cpp syslog.cpp)
add_library(MacCompat::darwin ALIAS logic_darwin)
target_sources(logic_darwin PRIVATE integer_conversion.cpp numeric_locale.cpp)
target_include_directories(logic_darwin
    PUBLIC include
    PRIVATE "${PROJECT_SOURCE_DIR}/third_party/darling-libc")
target_link_libraries(logic_darwin PUBLIC MacCompat::utils PRIVATE logic_warnings logic_options Threads::Threads)

if(BUILD_TESTING)
    add_executable(darwin-file-status-unit-tests tests/file_status_test.cpp)
    target_link_libraries(darwin-file-status-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main)
    add_test(NAME darwin-file-status.unit COMMAND darwin-file-status-unit-tests)
    set_tests_properties(darwin-file-status.unit PROPERTIES LABELS "fast;unit")

    add_executable(darwin-memory-unit-tests tests/darwin_memory_test.cpp)
    target_link_libraries(darwin-memory-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main)
    add_test(NAME darwin-memory.unit COMMAND darwin-memory-unit-tests)
    set_tests_properties(darwin-memory.unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT_MODIFICATION "ASAN_OPTIONS=string_append::allocator_may_return_null=1")

    add_executable(darwin-locale-unit-tests tests/locale_test.cpp)
    target_link_libraries(darwin-locale-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main Threads::Threads)
    add_test(NAME darwin-locale.unit COMMAND darwin-locale-unit-tests)
    set_tests_properties(darwin-locale.unit PROPERTIES LABELS "fast;unit")

    add_executable(darwin-io-unit-tests tests/darwin_io_test.cpp tests/open_lock_test.cpp)
    target_link_libraries(darwin-io-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main)
    add_test(NAME darwin-io.unit COMMAND darwin-io-unit-tests)
    set_tests_properties(darwin-io.unit PROPERTIES LABELS "fast;unit")

    add_executable(darwin-math-unit-tests tests/darwin_math_test.cpp)
    target_link_libraries(darwin-math-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main)
    add_test(NAME darwin-math.unit COMMAND darwin-math-unit-tests)
    set_tests_properties(darwin-math.unit PROPERTIES LABELS "fast;unit")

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

    add_executable(darwin-numeric-locale-unit-tests tests/numeric_locale_test.cpp)
    target_link_libraries(darwin-numeric-locale-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::darwin GTest::gtest_main Threads::Threads)
    add_test(NAME darwin-numeric-locale.unit COMMAND darwin-numeric-locale-unit-tests)
    set_tests_properties(darwin-numeric-locale.unit PROPERTIES LABELS "fast;unit")
endif()
