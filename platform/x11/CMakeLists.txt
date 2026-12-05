find_package(X11 REQUIRED)

add_library(logic_x11_keyboard SHARED x11_keyboard.c)
add_library(MacCompat::x11_keyboard ALIAS logic_x11_keyboard)
target_include_directories(logic_x11_keyboard PUBLIC include)
target_link_libraries(logic_x11_keyboard PRIVATE logic_warnings logic_options X11::X11)
set_target_properties(logic_x11_keyboard PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

add_library(logic_x11_input_idle x11_input_idle.cpp)
add_library(MacCompat::x11_input_idle ALIAS logic_x11_input_idle)
target_include_directories(logic_x11_input_idle PUBLIC include)
target_link_libraries(logic_x11_input_idle PRIVATE logic_warnings logic_options)
set_property(TARGET logic_x11_input_idle PROPERTY LOGIC_HAVE_XSS 0)
if(TARGET X11::Xss)
    target_compile_definitions(logic_x11_input_idle PRIVATE LOGIC_HAVE_XSS)
    target_link_libraries(logic_x11_input_idle PRIVATE X11::Xss)
    set_property(TARGET logic_x11_input_idle PROPERTY LOGIC_HAVE_XSS 1)
endif()

if(BUILD_TESTING)
    add_executable(x11-backend-unit-tests tests/no_display_test.cpp)
    target_link_libraries(x11-backend-unit-tests PRIVATE logic_warnings logic_options
        MacCompat::x11_input_idle MacCompat::x11_keyboard GTest::gtest_main)
    add_test(NAME x11-backend.no-display COMMAND "${CMAKE_COMMAND}" -E env --unset=DISPLAY
        "$<TARGET_FILE:x11-backend-unit-tests>")
    set_tests_properties(x11-backend.no-display PROPERTIES LABELS "fast;unit")
endif()
