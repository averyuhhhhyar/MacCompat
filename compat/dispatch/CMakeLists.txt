include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")

add_gnustep_arc_library(logic_dispatch dispatch_bridge.m
    include/logic_compat/dispatch/dispatch_bridge.h
    "-isystem;${PROJECT_SOURCE_DIR}/third_party/libdispatch/src/BlocksRuntime"
    "$<TARGET_FILE:logic_native_dispatch>")
add_library(MacCompat::dispatch ALIAS logic_dispatch)

if(BUILD_TESTING)
    add_executable(dispatch-unit-tests tests/dispatch_test.cpp)
    target_link_libraries(dispatch-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::dispatch GTest::gtest_main)
    add_test(NAME dispatch.unit COMMAND dispatch-unit-tests)
    set_tests_properties(dispatch.unit PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
