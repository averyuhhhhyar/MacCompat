add_subdirectory(nib)

if(BUILD_TESTING)
    add_executable(imageio-format-unit-tests tests/imageio_format_test.cpp)
    target_include_directories(imageio-format-unit-tests PRIVATE gnustep)
    target_link_libraries(imageio-format-unit-tests
        PRIVATE logic_warnings logic_options GTest::gtest_main)
    add_test(NAME imageio-format.unit COMMAND imageio-format-unit-tests)
    set_tests_properties(imageio-format.unit PROPERTIES LABELS "fast;unit")
endif()

if(NOT LOGIC_GNUSTEP_GUI)
    return()
endif()

find_package(LibXml2 2.14 REQUIRED)
add_library(logic_webkit_notes STATIC gnustep/webkit_notes.c)
target_link_libraries(logic_webkit_notes PRIVATE logic_warnings logic_options LibXml2::LibXml2)
set_target_properties(logic_webkit_notes PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(BUILD_TESTING)
    add_executable(webkit-notes-unit-tests tests/webkit_notes_test.cpp)
    target_include_directories(webkit-notes-unit-tests PRIVATE gnustep)
    target_link_libraries(webkit-notes-unit-tests
        PRIVATE logic_warnings logic_options logic_webkit_notes GTest::gtest_main)
    add_test(NAME webkit-notes.unit COMMAND webkit-notes-unit-tests)
    set_tests_properties(webkit-notes.unit PROPERTIES LABELS "fast;unit")
endif()

include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
set(appkit_support "${CMAKE_BINARY_DIR}/lib/liblogic_appkit_support.so")
set(webkit_object "${CMAKE_CURRENT_BINARY_DIR}/webkit.o")
set(keyboard_observer_object "${CMAKE_CURRENT_BINARY_DIR}/keyboard_observer.o")
set(appkit_support_flags ${gnustep_support_flags} -DGNU_GUI_LIBRARY=1
    "-I$<TARGET_PROPERTY:MacCompat::x11_keyboard,INTERFACE_INCLUDE_DIRECTORIES>")
set(support_header gnustep/gnustep_support.h)
set(keyboard_header
    "$<TARGET_PROPERTY:MacCompat::x11_keyboard,INTERFACE_INCLUDE_DIRECTORIES>/logic_compat/platform/x11_keyboard.h")
add_custom_command(OUTPUT "${webkit_object}"
    COMMAND ${LOGIC_OBJC_CLANG} ${appkit_support_flags} -fobjc-arc
        -c "${CMAKE_CURRENT_SOURCE_DIR}/gnustep/webkit.m" -o "${webkit_object}"
    DEPENDS gnustep/webkit.m gnustep/webkit_notes.h vendored_gnustep_gui
    VERBATIM)
add_custom_command(OUTPUT "${keyboard_observer_object}"
    COMMAND ${LOGIC_OBJC_CLANG} ${appkit_support_flags} ${gnustep_support_sanitizer}
        -c "${CMAKE_CURRENT_SOURCE_DIR}/gnustep/keyboard_observer.m"
        -o "${keyboard_observer_object}"
    DEPENDS gnustep/keyboard_observer.m "${support_header}" "${keyboard_header}" vendored_gnustep_gui
    VERBATIM)
set(appkit_support_sources
    gnustep/coregraphics.m gnustep/events.m gnustep/imageio.m gnustep/keyboard_layout.m
    gnustep/nib.m gnustep/policy.m gnustep/quartz_composer.m gnustep/quartz_core.m)
list(TRANSFORM appkit_support_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
add_custom_command(OUTPUT "${appkit_support}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
    COMMAND ${LOGIC_OBJC_CLANG} -shared ${appkit_support_flags}
        ${appkit_support_sources} "${webkit_object}" "${keyboard_observer_object}"
        "$<TARGET_FILE:logic_webkit_notes>" "$<TARGET_FILE:MacCompat::x11_keyboard>"
        -L "${gnustep_prefix}/lib" -lgnustep-gui -lgnustep-base -lobjc
        "$<TARGET_FILE:LibXml2::LibXml2>"
        "-Wl,-rpath,$<TARGET_FILE_DIR:MacCompat::x11_keyboard>"
        "-Wl,-rpath,${gnustep_prefix}/lib" -Wl,-soname,liblogic_appkit_support.so
        -o "${appkit_support}"
    DEPENDS ${appkit_support_sources} "${support_header}"
        gnustep/imageio_format.h gnustep/webkit_notes.h "${keyboard_header}" logic_x11_keyboard
        "${webkit_object}" "${keyboard_observer_object}" logic_webkit_notes LibXml2::LibXml2
        vendored_gnustep_gui vendored_gnustep_back
    VERBATIM)
add_custom_target(logic_appkit_support_build DEPENDS "${appkit_support}")
add_library(logic_appkit_support SHARED IMPORTED GLOBAL)
set_target_properties(logic_appkit_support PROPERTIES
    IMPORTED_LOCATION "${appkit_support}" IMPORTED_SONAME liblogic_appkit_support.so)
add_dependencies(logic_appkit_support logic_appkit_support_build)

add_library(logic_appkit gnustep_appkit.cpp guest_exports.cpp)
add_library(MacCompat::appkit ALIAS logic_appkit)
target_include_directories(logic_appkit PUBLIC include)
target_link_libraries(logic_appkit
    PUBLIC MacCompat::macho
    PRIVATE logic_appkit_support logic_warnings logic_options
        MacCompat::bundle MacCompat::logging MacCompat::nib
        MacCompat::objc_host MacCompat::x11_input_idle logic_gnustep_gui)

if(BUILD_TESTING)
    add_executable(appkit-guest-exports-tests tests/guest_exports_test.cpp)
    target_link_libraries(appkit-guest-exports-tests PRIVATE
        logic_warnings logic_options MacCompat::appkit GTest::gtest_main)
    add_test(NAME appkit.guest-exports COMMAND appkit-guest-exports-tests)
    set_tests_properties(appkit.guest-exports PROPERTIES LABELS "fast;unit"
        ENVIRONMENT "${gnustep_test_environment}")
endif()
