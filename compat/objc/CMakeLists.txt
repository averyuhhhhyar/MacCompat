add_library(logic_objc_host INTERFACE)
add_library(MacCompat::objc_host ALIAS logic_objc_host)
target_include_directories(logic_objc_host INTERFACE host/include)
target_link_libraries(logic_objc_host INTERFACE logic_gnustep_base)

add_library(logic_objc darwin/image.cpp darwin/messenger.S darwin/exception_table.cpp
    darwin/image_notifications.cpp darwin/ivar_ownership.cpp gnu/adapter.cpp gnu/exception_frames.cpp gnu/ivar_ownership.c)
set_source_files_properties(gnu/ivar_ownership.c PROPERTIES
    COMPILE_OPTIONS "-idirafter;${PROJECT_SOURCE_DIR}/third_party/libobjc2")
add_library(MacCompat::objc ALIAS logic_objc)
target_include_directories(logic_objc PUBLIC include)
target_link_libraries(logic_objc
    PUBLIC MacCompat::macho
    PRIVATE MacCompat::objc_host logic_warnings logic_options)
if(LOGIC_GNUSTEP_GUI)
    target_compile_definitions(logic_objc PRIVATE LOGIC_GNUSTEP_GUI)
    target_sources(logic_objc PRIVATE gnu/text_field_alignment.cpp)
endif()

if(BUILD_TESTING)
    add_subdirectory(tests/dynamic-ivars)
    add_executable(objc-ivar-layout-tests tests/ivar_layout_test.cpp darwin/ivar_ownership.cpp)
    target_link_libraries(objc-ivar-layout-tests PRIVATE logic_options logic_warnings
        MacCompat::macho GTest::gtest_main)
    target_include_directories(objc-ivar-layout-tests PRIVATE include)
    add_test(NAME objc.ivar-layout COMMAND objc-ivar-layout-tests)
    set_tests_properties(objc.ivar-layout PROPERTIES LABELS "fast;unit")
    add_executable(objc-ivar-reflection-tests tests/ivar_reflection_test.cpp)
    target_link_libraries(objc-ivar-reflection-tests PRIVATE logic_warnings logic_options
        GTest::gtest_main MacCompat::objc MacCompat::objc_host)
    add_test(NAME objc.ivar-reflection COMMAND objc-ivar-reflection-tests)
    set_tests_properties(objc.ivar-reflection PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
    add_executable(objc-exception-table-tests tests/exception_table_test.cpp darwin/exception_table.cpp
        "${PROJECT_SOURCE_DIR}/tests/fixtures/typed-exception/table_test.cpp")
    target_link_libraries(objc-exception-table-tests PRIVATE logic_warnings logic_options
        MacCompat::utils GTest::gtest_main)
    add_test(NAME objc.exception-table COMMAND objc-exception-table-tests)
    set_tests_properties(objc.exception-table PROPERTIES LABELS "fast;unit")
    add_executable(gnustep-foundation-probe tests/gnustep_foundation_probe.cpp)
    target_link_libraries(gnustep-foundation-probe
        PRIVATE logic_warnings logic_options GTest::gtest_main MacCompat::objc_host)
    add_test(NAME foundation.probe COMMAND gnustep-foundation-probe)
    set_tests_properties(foundation.probe PROPERTIES LABELS "integration"
        ENVIRONMENT "${gnustep_test_environment}")
    if(LOGIC_GNUSTEP_FOREIGN_ISA)
        add_subdirectory(tests/foreign-isa)
    endif()
endif()
