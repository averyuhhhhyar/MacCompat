cmake_minimum_required(VERSION 3.25)
project(LogicCompat LANGUAGES C CXX)

if(NOT CMAKE_C_COMPILER_ID STREQUAL "GNU" OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "Use GCC and G++ (see the dev preset).")
endif()
message(STATUS "G++ ${CMAKE_CXX_COMPILER_VERSION}: ${CMAKE_CXX_COMPILER}")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    execute_process(COMMAND "${CCACHE_PROGRAM}" --version RESULT_VARIABLE ccache_status
        OUTPUT_QUIET ERROR_QUIET)
    if(ccache_status STREQUAL "0")
        foreach(lang C CXX)
            if(NOT DEFINED CMAKE_${lang}_COMPILER_LAUNCHER)
                set(CMAKE_${lang}_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
            endif()
        endforeach()
    endif()
endif()

include(CheckLinkerFlag)
find_program(MOLD_PROGRAM mold)
if(MOLD_PROGRAM)
    check_linker_flag(CXX "-fuse-ld=mold" GCC_CAN_LINK_WITH_MOLD)
    if(GCC_CAN_LINK_WITH_MOLD)
        add_link_options(-fuse-ld=mold)
    endif()
endif()

add_library(logic_warnings INTERFACE)
target_compile_options(logic_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)

add_library(logic_options INTERFACE)
set(LOGIC_SANITIZER "" CACHE STRING "Instrument the build: address,undefined or thread")
if(LOGIC_SANITIZER)
    if(NOT LOGIC_SANITIZER MATCHES "^(address,undefined|thread)$")
        message(FATAL_ERROR "Unsupported LOGIC_SANITIZER: ${LOGIC_SANITIZER}")
    endif()
    # Instrument both sides of calls into vendored libraries.
    add_compile_options(-O1 -g "-fsanitize=${LOGIC_SANITIZER}" -fno-omit-frame-pointer)
    add_link_options("-fsanitize=${LOGIC_SANITIZER}")
else()
    target_compile_options(logic_options INTERFACE
        "$<$<CONFIG:Debug>:-Og;-ggdb3;-fno-omit-frame-pointer>")
    add_compile_definitions("$<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>")
endif()

option(LOGIC_BUILD_SDL "Build the vendored SDL GUI library" OFF)
include(CTest)
add_subdirectory(third_party)

add_library(logic_macho src/loader/macho_inspector.cpp)
target_include_directories(logic_macho PUBLIC include)
target_link_libraries(logic_macho PRIVATE logic_warnings logic_options)

add_library(logic_logging src/logging/logging.cpp)
target_include_directories(logic_logging PUBLIC include)
target_link_libraries(logic_logging PRIVATE logic_warnings logic_options spdlog::spdlog)

add_executable(macho-inspect src/tools/macho_inspect/main.cpp)
target_link_libraries(macho-inspect
    PRIVATE logic_warnings logic_options logic_macho logic_logging)

if(BUILD_TESTING)
    add_executable(macho-inspector-unit-tests tests/unit/macho_inspector_test.cpp)
    target_link_libraries(macho-inspector-unit-tests
        PRIVATE logic_warnings logic_options logic_macho GTest::gtest_main)
    add_test(NAME macho-inspector.unit COMMAND macho-inspector-unit-tests)
    set_tests_properties(macho-inspector.unit PROPERTIES LABELS "fast;unit")

    add_executable(macho-inspector-cli-smoke tests/integration/cli_smoke.cpp)
    target_link_libraries(macho-inspector-cli-smoke
        PRIVATE logic_warnings logic_options GTest::gtest_main)
    add_dependencies(macho-inspector-cli-smoke macho-inspect)
    add_test(NAME macho-inspector.cli-smoke COMMAND macho-inspector-cli-smoke
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:macho-inspect>")
    set_tests_properties(macho-inspector.cli-smoke PROPERTIES LABELS "integration")
endif()
