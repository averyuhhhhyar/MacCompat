include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")

set(corefoundation_support "${CMAKE_BINARY_DIR}/lib/liblogic_corefoundation.so")
set(corefoundation_include "${CMAKE_CURRENT_SOURCE_DIR}/include")
set(corefoundation_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/cf_bundle.m"
    "${CMAKE_CURRENT_SOURCE_DIR}/cf_preferences.m")
add_custom_command(OUTPUT "${corefoundation_support}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
    COMMAND ${LOGIC_OBJC_CLANG} -shared ${gnustep_support_flags} ${gnustep_support_sanitizer}
        -fobjc-arc "-I${corefoundation_include}" ${corefoundation_sources}
        -L "${gnustep_prefix}/lib" -lgnustep-base -lobjc
        "-Wl,-rpath,${gnustep_prefix}/lib" -Wl,-soname,liblogic_corefoundation.so
        -o "${corefoundation_support}"
    DEPENDS ${corefoundation_sources} vendored_gnustep_base
        include/logic_compat/corefoundation/cf_bundle.h
        include/logic_compat/corefoundation/cf_preferences.h
    VERBATIM)
add_custom_target(logic_corefoundation_build DEPENDS "${corefoundation_support}")
add_library(logic_corefoundation SHARED IMPORTED GLOBAL)
add_library(MacCompat::corefoundation ALIAS logic_corefoundation)
set_target_properties(logic_corefoundation PROPERTIES
    IMPORTED_LOCATION "${corefoundation_support}"
    IMPORTED_SONAME liblogic_corefoundation.so
    INTERFACE_INCLUDE_DIRECTORIES "${corefoundation_include}")
add_dependencies(logic_corefoundation logic_corefoundation_build)

if(BUILD_TESTING)
    add_executable(corefoundation-gnustep-unit-tests tests/corefoundation_test.cpp)
    target_link_libraries(corefoundation-gnustep-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::corefoundation GTest::gtest_main)
    add_test(NAME corefoundation.gnustep-unit COMMAND corefoundation-gnustep-unit-tests)
    set_tests_properties(corefoundation.gnustep-unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
