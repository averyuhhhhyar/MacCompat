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
set(appkit_support_flags ${gnustep_support_flags} -DGNU_GUI_LIBRARY=1
    "-I$<TARGET_PROPERTY:MacCompat::x11_keyboard,INTERFACE_INCLUDE_DIRECTORIES>")
set(appkit_support_objects)
foreach(name IN ITEMS application_icon coregraphics events imageio keyboard_layout nib policy
        quartz_composer quartz_core webkit keyboard_observer storyboard storyboard_plist)
    set(source "${CMAKE_CURRENT_SOURCE_DIR}/gnustep/${name}.m")
    set(object "${CMAKE_CURRENT_BINARY_DIR}/${name}.o")
    set(source_flags)
    if(name STREQUAL "application_icon")
        set(source_flags ${gnustep_support_sanitizer}
            "-I$<TARGET_PROPERTY:MacCompat::corefoundation,INTERFACE_INCLUDE_DIRECTORIES>")
    elseif(name STREQUAL "webkit")
        set(source_flags -fobjc-arc)
    elseif(name STREQUAL "storyboard_plist")
        set(source_flags ${gnustep_support_sanitizer} -fobjc-arc)
    elseif(name STREQUAL "keyboard_observer" OR name STREQUAL "storyboard")
        set(source_flags ${gnustep_support_sanitizer})
    endif()
    add_custom_command(OUTPUT "${object}"
        COMMAND ${LOGIC_OBJC_CLANG} ${appkit_support_flags} ${source_flags}
            -MD -MF "${object}.d" -MQ "${object}" -c "${source}" -o "${object}"
        DEPENDS "${source}" vendored_gnustep_gui
        DEPFILE "${object}.d"
        COMMENT "Compiling AppKit Objective-C ${name}.m"
        VERBATIM)
    list(APPEND appkit_support_objects "${object}")
endforeach()
add_custom_command(OUTPUT "${appkit_support}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
    COMMAND ${LOGIC_OBJC_CLANG} -shared -pthread ${appkit_support_objects}
        "$<TARGET_FILE:logic_webkit_notes>" "$<TARGET_FILE:MacCompat::x11_keyboard>"
        "$<TARGET_FILE:MacCompat::corefoundation>"
        -L "${gnustep_prefix}/lib" -lgnustep-gui -lgnustep-base -lobjc
        "$<TARGET_FILE:LibXml2::LibXml2>"
        "-Wl,-rpath,$<TARGET_FILE_DIR:MacCompat::x11_keyboard>"
        "-Wl,-rpath,$<TARGET_FILE_DIR:MacCompat::corefoundation>"
        "-Wl,-rpath,${gnustep_prefix}/lib" -Wl,-soname,liblogic_appkit_support.so
        -o "${appkit_support}"
    DEPENDS ${appkit_support_objects} logic_webkit_notes logic_x11_keyboard
        MacCompat::corefoundation LibXml2::LibXml2 vendored_gnustep_back
    COMMENT "Linking GNUstep AppKit support"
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
    PUBLIC MacCompat::macho_host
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
    add_subdirectory(tests/pasteboard)
    if(LOGIC_TEST_GUEST_INITIALIZERS)
        add_subdirectory(tests/tab-header)
        add_test(NAME appkit.compiled-storyboard
            COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/storyboard/run.sh"
                "$<TARGET_FILE:macho-run>" "$<TARGET_FILE:objc-fixture-test>"
                "${LOGIC_FIXTURE_CLANG}" "${LOGIC_FIXTURE_LD64}" "${LOGIC_FIXTURE_PYTHON}")
        set_tests_properties(appkit.compiled-storyboard PROPERTIES LABELS "integration"
            ENVIRONMENT "${gnustep_test_environment}" TIMEOUT 60 SKIP_RETURN_CODE 77)
    endif()
endif()
