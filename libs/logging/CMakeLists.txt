add_library(logic_logging logging.cpp)
add_library(MacCompat::logging ALIAS logic_logging)
target_include_directories(logic_logging PUBLIC include)
target_compile_definitions(logic_logging PUBLIC
    "SPDLOG_ACTIVE_LEVEL=$<IF:$<CONFIG:Release,RelWithDebInfo>,SPDLOG_LEVEL_INFO,SPDLOG_LEVEL_TRACE>")
target_link_libraries(logic_logging PUBLIC spdlog::spdlog PRIVATE logic_warnings logic_options)

if(BUILD_TESTING)
    add_executable(logging-unit-tests tests/logging_test.cpp)
    target_link_libraries(logging-unit-tests
        PRIVATE logic_warnings logic_options MacCompat::logging GTest::gtest_main)
    add_test(NAME logging.unit COMMAND logging-unit-tests)
    set_tests_properties(logging.unit PROPERTIES LABELS "fast;unit")

    add_test(NAME logging.compile-time-format-check
        COMMAND "${CMAKE_COMMAND}"
            "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
            "-DLOGGING_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DSPDLOG_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/third_party/spdlog/include"
            "-DLOGIC_USE_STD_FORMAT=${LOGIC_USE_STD_FORMAT}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/compile_time_format_check.cmake")
    set_tests_properties(logging.compile-time-format-check PROPERTIES LABELS "fast;unit")
endif()

if(LOGIC_BUILD_BENCHMARKS)
    add_executable(logging-bench logging_bench.cpp)
    target_link_libraries(logging-bench PRIVATE logic_warnings logic_options MacCompat::logging)
    target_compile_definitions(logging-bench PRIVATE LOGIC_BENCH_WRAP_ALLOCATORS=1)
    target_link_options(logging-bench PRIVATE
        "LINKER:--wrap=malloc" "LINKER:--wrap=calloc" "LINKER:--wrap=realloc")
endif()
