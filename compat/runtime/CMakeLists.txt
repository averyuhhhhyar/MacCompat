include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
set(runtime_support "${CMAKE_BINARY_DIR}/lib/liblogic_runtime_support.so")
set(runtime_support_sources cf_bundle.m cf_preferences.m core_data_descriptors.m dispatch_bridge.m)
list(TRANSFORM runtime_support_sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
add_custom_command(OUTPUT "${runtime_support}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
    COMMAND ${LOGIC_OBJC_CLANG} -shared ${gnustep_support_flags} ${gnustep_support_sanitizer}
        -fobjc-arc -isystem "${PROJECT_SOURCE_DIR}/third_party/libdispatch/src/BlocksRuntime"
        ${runtime_support_sources}
        "$<TARGET_FILE:logic_native_dispatch>" -L "${gnustep_prefix}/lib" -lgnustep-base -lobjc
        "-Wl,-rpath,${gnustep_prefix}/lib" -Wl,-soname,liblogic_runtime_support.so
        -o "${runtime_support}"
    DEPENDS ${runtime_support_sources} cf_bundle.h cf_preferences.h dispatch_bridge.h
        "$<TARGET_FILE:logic_native_dispatch>" vendored_gnustep_base
    VERBATIM)
add_custom_target(logic_runtime_support_build DEPENDS "${runtime_support}")
add_library(logic_runtime_support SHARED IMPORTED GLOBAL)
set_target_properties(logic_runtime_support PROPERTIES
    IMPORTED_LOCATION "${runtime_support}" IMPORTED_SONAME liblogic_runtime_support.so)
add_dependencies(logic_runtime_support logic_runtime_support_build)

add_library(logic_runtime
    application_services_image.cpp elf_exports.cpp gnustep_images.cpp
    launch.cpp os_log_image.cpp security_image.cpp service_management_image.cpp)
add_library(MacCompat::runtime ALIAS logic_runtime)
target_include_directories(logic_runtime PUBLIC include)
target_link_libraries(logic_runtime
    PUBLIC MacCompat::macho
    PRIVATE logic_warnings logic_options MacCompat::bundle MacCompat::cf_encoding
        MacCompat::darwin MacCompat::logging MacCompat::objc MacCompat::objc_host
        logic_runtime_support)
if(LOGIC_GNUSTEP_GUI)
    target_compile_definitions(logic_runtime PRIVATE LOGIC_GNUSTEP_GUI)
    target_link_libraries(logic_runtime PRIVATE
        MacCompat::appkit MacCompat::x11_input_idle logic_gnustep_gui)
endif()
