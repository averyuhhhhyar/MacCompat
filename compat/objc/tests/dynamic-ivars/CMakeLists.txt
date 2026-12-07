if(CMAKE_OBJCXX_COMPILER)
    execute_process(COMMAND ${CMAKE_OBJCXX_COMPILER} -x objective-c++ -fobjc-runtime=gnustep-2.0
        -fobjc-arc -fsyntax-only /dev/null RESULT_VARIABLE arc_status ERROR_QUIET)
    if(NOT arc_status STREQUAL "0")
        message(FATAL_ERROR "objc-dynamic-ivar-tests needs GNUstep ARC. Select "
            "-DCMAKE_OBJCXX_COMPILER=${LOGIC_OBJC_CLANGXX} for this build.")
    endif()
else()
    set(CMAKE_OBJCXX_COMPILER "${LOGIC_OBJC_CLANGXX}")
endif()
enable_language(OBJCXX)
include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
add_executable(objc-dynamic-ivar-tests dynamic_ivars.mm)
set_target_properties(objc-dynamic-ivar-tests PROPERTIES LINKER_LANGUAGE CXX
    OBJCXX_STANDARD 23 OBJCXX_STANDARD_REQUIRED ON OBJCXX_EXTENSIONS OFF)
target_compile_options(objc-dynamic-ivar-tests PRIVATE ${gnustep_support_flags} -fobjc-arc
    -idirafter "${PROJECT_SOURCE_DIR}/third_party/libobjc2")
target_link_libraries(objc-dynamic-ivar-tests PRIVATE logic_options logic_warnings
    GTest::gtest_main logic_gnustep_base)
add_test(NAME objc.dynamic-ivars COMMAND objc-dynamic-ivar-tests)
set_tests_properties(objc.dynamic-ivars PROPERTIES LABELS "fast;unit"
    ENVIRONMENT "${gnustep_test_environment}")
