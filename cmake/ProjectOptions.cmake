if(NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$" OR
        NOT CMAKE_C_COMPILER_ID STREQUAL CMAKE_CXX_COMPILER_ID)
    message(FATAL_ERROR "Select a matching GCC/G++ or Clang/Clang++ host toolchain (see CONTRIBUTING.md).")
endif()
message(STATUS "Host C++: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}: ${CMAKE_CXX_COMPILER}")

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

add_library(logic_warnings INTERFACE)
target_compile_options(logic_warnings INTERFACE
    -Wall -Wextra -Wpedantic -Werror -Werror=unused-variable -Werror=unused-const-variable)

add_library(logic_options INTERFACE)
include(CheckLinkerFlag)
find_program(MOLD_PROGRAM mold)
if(MOLD_PROGRAM)
    check_linker_flag(CXX "-fuse-ld=mold" LOGIC_CAN_LINK_WITH_MOLD)
    if(LOGIC_CAN_LINK_WITH_MOLD)
        target_link_options(logic_options INTERFACE -fuse-ld=mold)
    endif()
endif()

set(LOGIC_SANITIZER "" CACHE STRING "Instrument the build: address,undefined or thread")
if(LOGIC_SANITIZER)
    if(NOT LOGIC_SANITIZER MATCHES "^(address,undefined|thread)$")
        message(FATAL_ERROR "Unsupported LOGIC_SANITIZER: ${LOGIC_SANITIZER}")
    endif()
    target_compile_options(logic_options INTERFACE
        -O1 -g "-fsanitize=${LOGIC_SANITIZER}" -fno-omit-frame-pointer)
    target_link_options(logic_options INTERFACE "-fsanitize=${LOGIC_SANITIZER}")
    if(LOGIC_SANITIZER STREQUAL "thread" AND LOGIC_GNUSTEP AND CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # GNUstep build tools also load the instrumented libobjc2. They and the
        # eventual host executable must share a single TSan runtime.
        block(PROPAGATE logic_clang_tsan)
            set(CMAKE_TRY_COMPILE_CONFIGURATION "${CMAKE_BUILD_TYPE}")
            set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
            get_target_property(host_link_options logic_options INTERFACE_LINK_OPTIONS)
            try_compile(linked SOURCE_FROM_CONTENT probe.cpp "int main() {}" NO_CACHE
                LINK_OPTIONS ${host_link_options} -shared-libsan "LINKER:--trace"
                OUTPUT_VARIABLE link_trace)
            string(REGEX MATCH "\n(trace: )?(/[^\n]*/libclang_rt\\.tsan[^/\n]*\\.so)\n" match "${link_trace}")
            set(logic_clang_tsan "${CMAKE_MATCH_2}")
            if(NOT linked OR NOT EXISTS "${logic_clang_tsan}")
                message(FATAL_ERROR "Cannot locate the Clang shared TSan library in the link trace:\n${link_trace}")
            endif()
        endblock()
        get_filename_component(logic_tsan_dir "${logic_clang_tsan}" DIRECTORY)
        # Keep commas in the directory literal when Clang forwards the rpath.
        set(logic_tsan_rpath "--for-linker=--rpath=${logic_tsan_dir}")
        set(logic_tsan_link_options -shared-libsan "${logic_tsan_rpath}")
        target_link_options(logic_options INTERFACE ${logic_tsan_link_options})
    endif()
else()
    target_compile_options(logic_options INTERFACE
        "$<$<CONFIG:Debug>:-Og;-ggdb3;-fno-omit-frame-pointer>")
    target_compile_definitions(logic_options INTERFACE "$<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>")
endif()
