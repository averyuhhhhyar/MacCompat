include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
add_gnustep_arc_library(logic_itunes_library library.m
    "include/logic_compat/itunes_library/library.h;library_export.h" "")
add_library(MacCompat::itunes_library ALIAS logic_itunes_library)

if(BUILD_TESTING)
    set(fixture "${PROJECT_SOURCE_DIR}/tests/fixtures/itunes-library")
    set(probe "${CMAKE_CURRENT_BINARY_DIR}/export-encoding-probe")
    add_custom_command(OUTPUT "${probe}"
        COMMAND ${LOGIC_OBJC_CLANG} ${gnustep_support_flags} ${gnustep_support_sanitizer} -fobjc-arc
            "-I${CMAKE_CURRENT_SOURCE_DIR}" "-I${CMAKE_CURRENT_SOURCE_DIR}/include"
            "${CMAKE_CURRENT_SOURCE_DIR}/library.m" "${fixture}/export_encoding.m"
            "-L${gnustep_prefix}/lib" "-Wl,-rpath,${gnustep_prefix}/lib" -lgnustep-base -lobjc -o "${probe}"
        DEPENDS library.m library_export.h include/logic_compat/itunes_library/library.h
            "${fixture}/export_encoding.m" vendored_gnustep_base VERBATIM)
    add_custom_target(itunes-library-export-encoding ALL DEPENDS "${probe}")
    add_test(NAME itunes-library.music-folder-encoding COMMAND sh "${fixture}/export_encoding.sh" "${probe}")
    set_tests_properties(itunes-library.music-folder-encoding PROPERTIES LABELS unit)
endif()
