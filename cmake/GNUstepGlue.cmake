# Clang builds the Objective-C glue against the locally built GNUstep SDK.
set(gnustep_prefix "${CMAKE_BINARY_DIR}/gnustep")
set(gnustep_support_flags
    -fPIC -g -O1 -Wall -Wextra -Wpedantic -Werror
    -fobjc-runtime=gnustep-2.0 -fblocks -fexceptions -fobjc-exceptions -pthread
    -D_NATIVE_OBJC_EXCEPTIONS -DGNUSTEP -DGNUSTEP_BASE_LIBRARY=1
    -DGNUSTEP_RUNTIME=1 -D_NONFRAGILE_ABI=1
    -isystem "${gnustep_prefix}/include")
set(gnustep_support_sanitizer "")
if(LOGIC_SANITIZER)
    list(APPEND gnustep_support_sanitizer "-fsanitize=${LOGIC_SANITIZER}" -fno-omit-frame-pointer)
endif()

function(add_gnustep_arc_library target sources headers extra_compile_flags)
    set(library "${CMAKE_BINARY_DIR}/lib/lib${target}.so")
    set(include_dir "${CMAKE_CURRENT_SOURCE_DIR}/include")
    list(TRANSFORM sources PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
    add_custom_command(OUTPUT "${library}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/lib"
        COMMAND ${LOGIC_OBJC_CLANG} -shared ${gnustep_support_flags} ${gnustep_support_sanitizer}
            -fobjc-arc "-I${include_dir}" ${extra_compile_flags} ${sources} ${ARGN}
            -L "${gnustep_prefix}/lib" -lgnustep-base -lobjc
            "-Wl,-rpath,${gnustep_prefix}/lib" "-Wl,-soname,lib${target}.so"
            -o "${library}"
        DEPENDS ${sources} ${headers} ${ARGN} vendored_gnustep_base
        VERBATIM)
    add_custom_target(${target}_build DEPENDS "${library}")
    add_library(${target} SHARED IMPORTED GLOBAL)
    set_target_properties(${target} PROPERTIES
        IMPORTED_LOCATION "${library}"
        IMPORTED_SONAME "lib${target}.so"
        INTERFACE_INCLUDE_DIRECTORIES "${include_dir}")
    add_dependencies(${target} ${target}_build)
endfunction()
