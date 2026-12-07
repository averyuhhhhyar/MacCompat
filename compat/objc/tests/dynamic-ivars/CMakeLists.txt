include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
set(source "${CMAKE_CURRENT_SOURCE_DIR}/dynamic_ivars.mm")
set(object "${CMAKE_CURRENT_BINARY_DIR}/dynamic_ivars.o")
get_property(gtest_includes TARGET GTest::gtest PROPERTY INTERFACE_INCLUDE_DIRECTORIES)
list(REMOVE_ITEM gtest_includes ${CMAKE_CXX_IMPLICIT_INCLUDE_DIRECTORIES})
set(gtest_flags)
foreach(directory IN LISTS gtest_includes)
    list(APPEND gtest_flags -isystem "${directory}")
endforeach()
add_custom_command(OUTPUT "${object}"
    COMMAND ${LOGIC_OBJC_CLANGXX} ${gnustep_support_flags} ${gnustep_support_sanitizer}
        -std=c++23 -fobjc-arc -idirafter "${PROJECT_SOURCE_DIR}/third_party/libobjc2"
        ${gtest_flags}
        -MD -MF "${object}.d" -MQ "${object}" -c "${source}" -o "${object}"
    DEPENDS "${source}" vendored_gnustep_base
    DEPFILE "${object}.d"
    VERBATIM)
add_executable(objc-dynamic-ivar-tests "${object}")
set_target_properties(objc-dynamic-ivar-tests PROPERTIES LINKER_LANGUAGE CXX)
target_link_libraries(objc-dynamic-ivar-tests PRIVATE logic_options GTest::gtest_main logic_gnustep_base)
add_test(NAME objc.dynamic-ivars COMMAND objc-dynamic-ivar-tests)
set_tests_properties(objc.dynamic-ivars PROPERTIES LABELS "fast;unit"
    ENVIRONMENT "${gnustep_test_environment}")
