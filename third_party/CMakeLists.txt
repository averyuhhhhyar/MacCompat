# Keep sanitizer coverage of native third-party targets without project warning flags.
if(LOGIC_SANITIZER)
    add_compile_options(-O1 -g "-fsanitize=${LOGIC_SANITIZER}" -fno-omit-frame-pointer)
    add_link_options("-fsanitize=${LOGIC_SANITIZER}" ${logic_tsan_link_options})
else()
    add_compile_definitions("$<$<CONFIG:Debug>:_GLIBCXX_ASSERTIONS>")
endif()
if(LOGIC_CAN_LINK_WITH_MOLD)
    add_link_options(-fuse-ld=mold)
endif()

set(SPDLOG_INSTALL OFF CACHE BOOL "")
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "")
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "")
set(SPDLOG_USE_STD_FORMAT "${LOGIC_USE_STD_FORMAT}" CACHE BOOL "" FORCE)
add_subdirectory(spdlog EXCLUDE_FROM_ALL SYSTEM)

if(LOGIC_BUILD_SDL)
    # Audio is never an SDL backend in this project, including on reconfiguration.
    set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
    set(SDL_PIPEWIRE OFF CACHE BOOL "" FORCE)
    foreach(feature X11 KMSDRM GPU VULKAN JOYSTICK HAPTIC HIDAPI CAMERA POWER SENSOR
            TESTS TEST_LIBRARY EXAMPLES INSTALL UNINSTALL)
        set(SDL_${feature} OFF CACHE BOOL "")
    endforeach()
    add_subdirectory(SDL SYSTEM)
endif()

if(LOGIC_GNUSTEP)
    # The GNUstep Objective-C runtime and Foundation are Objective-C, which the
    # project's GCC cannot compile here, so they are built by clang into
    # ${CMAKE_BINARY_DIR}/gnustep and used as shared libraries. Changing their
    # sources needs a fresh build directory.
    include(ExternalProject)
    include(ProcessorCount)
    find_program(LOGIC_OBJC_CLANG NAMES clang-21 clang-20 clang-19 clang-18 clang)
    find_program(LOGIC_OBJC_CLANGXX NAMES clang++-21 clang++-20 clang++-19 clang++-18 clang++)
    find_program(LOGIC_GNU_MAKE NAMES gmake make)
    if(NOT LOGIC_OBJC_CLANG OR NOT LOGIC_OBJC_CLANGXX OR NOT LOGIC_GNU_MAKE)
        message(FATAL_ERROR "LOGIC_GNUSTEP needs clang, clang++ and GNU make to build the "
            "vendored Objective-C runtime and Foundation. Install them or pass -DLOGIC_GNUSTEP=OFF.")
    endif()
    ProcessorCount(gnustep_jobs)
    if(gnustep_jobs EQUAL 0)
        set(gnustep_jobs 2)
    endif()
    set(gnustep_prefix "${CMAKE_BINARY_DIR}/gnustep")
    set(gnustep_objc "${gnustep_prefix}/lib/libobjc.so.4.6")
    set(gnustep_base "${gnustep_prefix}/lib/libgnustep-base.so.1.32")
    file(MAKE_DIRECTORY "${gnustep_prefix}/include")

    set(libobjc_sanitizer_flags "")
    if(LOGIC_SANITIZER STREQUAL "thread")
        # arc.mm is libobjc2's Objective-C++ unit. TSan must see its atomic
        # retain/release handoff when Foundation objects cross threads.
        set(tsan_runtime_link "-ltsan")
        if(logic_clang_tsan)
            set(tsan_runtime_link "\"${logic_clang_tsan}\" \"${logic_tsan_rpath}\"")
        endif()
        list(APPEND libobjc_sanitizer_flags
            "-DCMAKE_OBJCXX_FLAGS=-fsanitize=thread -fno-omit-frame-pointer"
            "-DCMAKE_SHARED_LINKER_FLAGS=-Wl,--push-state,--no-as-needed ${tsan_runtime_link} -Wl,--pop-state")
    endif()
    option(LOGIC_GNUSTEP_FOREIGN_ISA "Build the bounded Intel foreign-isa registration path" OFF)
    ExternalProject_Add(vendored_libobjc2
        SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2"
        CMAKE_ARGS
            -DCMAKE_C_COMPILER=${LOGIC_OBJC_CLANG} -DCMAKE_CXX_COMPILER=${LOGIC_OBJC_CLANGXX}
            -DCMAKE_OBJC_COMPILER=${LOGIC_OBJC_CLANG} -DCMAKE_OBJCXX_COMPILER=${LOGIC_OBJC_CLANGXX}
            -DCMAKE_ASM_COMPILER=${LOGIC_OBJC_CLANG} -DCMAKE_BUILD_TYPE=RelWithDebInfo
            -DCMAKE_INSTALL_PREFIX=${gnustep_prefix} -DCMAKE_INSTALL_LIBDIR=lib
            -DTESTS=OFF -DGNUSTEP_INSTALL_TYPE=NONE
            -DMACCOMPAT_FOREIGN_ISA=${LOGIC_GNUSTEP_FOREIGN_ISA}
            ${libobjc_sanitizer_flags}
            # Its hash map dependency comes from the vendored copy, never the network.
            -DCMAKE_DISABLE_FIND_PACKAGE_tsl-robin-map=ON -DFETCHCONTENT_FULLY_DISCONNECTED=ON
            -DFETCHCONTENT_SOURCE_DIR_ROBINMAP=${CMAKE_CURRENT_SOURCE_DIR}/robin-map
        BUILD_BYPRODUCTS "${gnustep_objc}")
    ExternalProject_Add_Step(vendored_libobjc2 track_local_patches
        COMMAND ${CMAKE_COMMAND} -E true
        DEPENDEES configure
        DEPENDERS build
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/runtime.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/ivar.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/ivar.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/objc/runtime.h")

    set(gnustep_dispatch "${gnustep_prefix}/lib/libdispatch.so")
    set(dispatch_sanitizer "")
    if(LOGIC_SANITIZER STREQUAL "thread")
        set(dispatch_sanitizer Thread)
    elseif(LOGIC_SANITIZER STREQUAL "address,undefined")
        set(dispatch_sanitizer "Address|Undefined")
    endif()
    ExternalProject_Add(vendored_libdispatch
        DEPENDS vendored_libobjc2
        SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libdispatch"
        LIST_SEPARATOR |
        CMAKE_ARGS
            -DCMAKE_C_COMPILER=${LOGIC_OBJC_CLANG} -DCMAKE_CXX_COMPILER=${LOGIC_OBJC_CLANGXX}
            -DCMAKE_BUILD_TYPE=RelWithDebInfo
            -DCMAKE_INSTALL_PREFIX=${gnustep_prefix} -DCMAKE_INSTALL_LIBDIR=lib
            -DCMAKE_INSTALL_RPATH=${gnustep_prefix}/lib
            -DENABLE_SWIFT=OFF -DENABLE_DTRACE=OFF -DBUILD_TESTING=OFF
            "-DDISPATCH_USE_SANITIZER=${dispatch_sanitizer}"
            -DBlocksRuntime_INCLUDE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/libdispatch/src/BlocksRuntime
            -DBlocksRuntime_LIBRARIES=${gnustep_objc}
        BUILD_BYPRODUCTS "${gnustep_dispatch}")
    set(dispatch_source "${CMAKE_CURRENT_SOURCE_DIR}/libdispatch")
    ExternalProject_Add_Step(vendored_libdispatch track_local_patches
        COMMAND ${CMAKE_COMMAND} -E true
        DEPENDEES configure
        DEPENDERS build
        DEPENDS "${dispatch_source}/CMakeLists.txt" "${dispatch_source}/dispatch/once.h"
            "${dispatch_source}/src/inline_internal.h" "${dispatch_source}/src/queue.c"
            "${dispatch_source}/src/object_internal.h"
            "${dispatch_source}/src/shims/lock.c" "${dispatch_source}/src/shims/yield.c")
    add_library(logic_native_dispatch SHARED IMPORTED GLOBAL)
    set_target_properties(logic_native_dispatch PROPERTIES
        IMPORTED_LOCATION "${gnustep_dispatch}" IMPORTED_SONAME libdispatch.so)
    add_dependencies(logic_native_dispatch vendored_libdispatch)

    set(gnustep_tool_flags
        "CC=${LOGIC_OBJC_CLANG}" "CXX=${LOGIC_OBJC_CLANGXX}" "CPPFLAGS=-I${gnustep_prefix}/include"
        "LDFLAGS=-L${gnustep_prefix}/lib -Wl,-rpath,${gnustep_prefix}/lib")
    ExternalProject_Add(vendored_gnustep_make
        DEPENDS vendored_libobjc2
        SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-make"
        CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=${gnustep_prefix} --with-layout=fhs
            --with-library-combo=ng-gnu-gnu --with-runtime-abi=gnustep-2.0
            --disable-importing-config-file --with-config-file=${gnustep_prefix}/etc/GNUstep.conf
            ${gnustep_tool_flags}
        BUILD_COMMAND ${LOGIC_GNU_MAKE} -j${gnustep_jobs}
        INSTALL_COMMAND ${LOGIC_GNU_MAKE} install)

    # An extra prefix may hold development files unpacked without system access.
    if(NOT DEFINED LOGIC_GNUSTEP_DEV_PREFIX AND
            EXISTS "${CMAKE_SOURCE_DIR}/.local-tools/sysroot/usr/include")
        set(LOGIC_GNUSTEP_DEV_PREFIX "${CMAKE_SOURCE_DIR}/.local-tools/sysroot/usr")
    endif()
    set(LOGIC_GNUSTEP_DEV_PREFIX "${LOGIC_GNUSTEP_DEV_PREFIX}" CACHE PATH
        "Extra prefix with development files for GNUstep")
    set(gnustep_dev_includes "")
    set(gnustep_dev_libraries "")
    set(gnustep_dev_pkgconfig "$ENV{PKG_CONFIG_PATH}")
    if(LOGIC_GNUSTEP_DEV_PREFIX)
        set(dev_lib "${LOGIC_GNUSTEP_DEV_PREFIX}/lib/x86_64-linux-gnu")
        set(gnustep_dev_includes "-I${LOGIC_GNUSTEP_DEV_PREFIX}/include -I${LOGIC_GNUSTEP_DEV_PREFIX}/include/x86_64-linux-gnu")
        set(gnustep_dev_libraries "-L${dev_lib}")
        set(gnustep_dev_pkgconfig "${dev_lib}/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    endif()

    option(LOGIC_GNUSTEP_URLSESSION "Enable GNUstep Base NSURLSession with system libcurl" ON)
    set(gnustep_urlsession_flags --disable-nsurlsession)
    if(LOGIC_GNUSTEP_URLSESSION)
        set(gnustep_urlsession_flags --enable-nsurlsession)
        if(LOGIC_GNUSTEP_DEV_PREFIX AND EXISTS "${LOGIC_GNUSTEP_DEV_PREFIX}/bin/curl-config")
            list(APPEND gnustep_urlsession_flags "--with-curl=${LOGIC_GNUSTEP_DEV_PREFIX}"
                "CPPFLAGS=${gnustep_dev_includes}" "LDFLAGS=${gnustep_dev_libraries}")
        endif()
    endif()

    # gnustep-base builds in its source tree, so it is built from a copy.
    set(gnustep_environment ${CMAKE_COMMAND} -E env
        "PATH=${gnustep_prefix}/bin:$ENV{PATH}"
        "GNUSTEP_MAKEFILES=${gnustep_prefix}/share/GNUstep/Makefiles")
    ExternalProject_Add(vendored_gnustep_base
        DEPENDS vendored_gnustep_make
        DOWNLOAD_COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base" <SOURCE_DIR>
        BUILD_IN_SOURCE ON
        CONFIGURE_COMMAND ${gnustep_environment} ./configure --prefix=${gnustep_prefix}
            --disable-tls --disable-zeroconf --disable-xslt --disable-libdispatch
            ${gnustep_urlsession_flags} CC=${LOGIC_OBJC_CLANG}
        # Reconfiguration may have changed the layout selected by generated headers.
        COMMAND ${gnustep_environment} ${LOGIC_GNU_MAKE} clean messages=no
        BUILD_COMMAND ${gnustep_environment} ${LOGIC_GNU_MAKE} -j${gnustep_jobs} messages=no
            "CPPFLAGS=-I<SOURCE_DIR>/Headers -I${gnustep_prefix}/include $ENV{CPPFLAGS}"
        INSTALL_COMMAND ${gnustep_environment} ${LOGIC_GNU_MAKE} install messages=no
        BUILD_BYPRODUCTS "${gnustep_base}")

    set(gnustep_base_patched_sources
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/NSKeyValueCoding+Caching.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/NSAffineTransform.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/GSArray.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/NSKVOSupport.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/NSThread.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/NSURLSession.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/NSURLSessionTask.m")
    ExternalProject_Add_Step(vendored_gnustep_base copy_patched_sources
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${gnustep_base_patched_sources} <SOURCE_DIR>/Source
        DEPENDEES configure
        DEPENDERS build
        DEPENDS ${gnustep_base_patched_sources})
    set(gnustep_base_patched_additions
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/Additions/GSObjCRuntime.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-base/Source/Additions/GSStandaloneXMLParser.m")
    ExternalProject_Add_Step(vendored_gnustep_base copy_patched_additions
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${gnustep_base_patched_additions}
            <SOURCE_DIR>/Source/Additions
        DEPENDEES configure
        DEPENDERS build
        DEPENDS ${gnustep_base_patched_additions})

    if(LOGIC_GNUSTEP_GUI)
        # AppKit (gnustep-gui) and its X11 and cairo backend (gnustep-back) need
        # development files for libtiff, libpng, cairo, freetype, fontconfig,
        # X11, Xext, Xt, Xmu, Xft, Xrender, Xrandr, Xcursor and Xfixes.
        find_file(LOGIC_TIFF_HEADER tiffio.h
            HINTS "${LOGIC_GNUSTEP_DEV_PREFIX}/include" "${LOGIC_GNUSTEP_DEV_PREFIX}/include/x86_64-linux-gnu")
        find_file(LOGIC_XT_HEADER X11/Intrinsic.h HINTS "${LOGIC_GNUSTEP_DEV_PREFIX}/include")
        if(NOT LOGIC_TIFF_HEADER OR NOT LOGIC_XT_HEADER)
            message(FATAL_ERROR "LOGIC_GNUSTEP_GUI needs libtiff-dev, libxt-dev and libxmu-dev (see "
                "docs/setup/environment.md), or pass -DLOGIC_GNUSTEP_GUI=OFF.")
        endif()
        set(gnustep_gui "${gnustep_prefix}/lib/libgnustep-gui.so.0.33")
        set(gnustep_gui_environment ${gnustep_environment}
            "PKG_CONFIG_PATH=${gnustep_dev_pkgconfig}")
        set(gnustep_gui_flags CC=${LOGIC_OBJC_CLANG}
            "CPPFLAGS=${gnustep_dev_includes}" "LDFLAGS=${gnustep_dev_libraries}")
        ExternalProject_Add(vendored_gnustep_gui
            DEPENDS vendored_gnustep_base
            DOWNLOAD_COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui" <SOURCE_DIR>
            BUILD_IN_SOURCE ON
            CONFIGURE_COMMAND ${gnustep_gui_environment} ./configure --prefix=${gnustep_prefix}
                --disable-jpeg --disable-ungif --disable-aspell --disable-sound --disable-speech
                --disable-speech-recognizer --disable-cups --disable-movie ${gnustep_gui_flags}
            BUILD_COMMAND ${gnustep_gui_environment} ${LOGIC_GNU_MAKE} -j${gnustep_jobs} messages=no
            INSTALL_COMMAND ${gnustep_gui_environment} ${LOGIC_GNU_MAKE} install messages=no
            BUILD_BYPRODUCTS "${gnustep_gui}")
        # Refresh local fixes in already configured builds as well as fresh ones.
        set(gnustep_gui_fixes
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/GSAutoLayoutEngine.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/GSAutoLayoutEngine.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/GSThemeDrawing.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/NSTabViewItem.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/GSNibLoading.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/NSLayoutConstraint.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/NSPasteboard.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/NSTabView.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/NSTextContainer.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/NSTextView.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-gui/Source/NSView.m")
        ExternalProject_Add_Step(vendored_gnustep_gui sync_local_fixes
            COMMAND ${CMAKE_COMMAND} -E copy_if_different ${gnustep_gui_fixes} <SOURCE_DIR>/Source
            DEPENDS ${gnustep_gui_fixes}
            DEPENDEES configure
            DEPENDERS build)
        # The backend is a bundle that gnustep-gui loads when the application starts.
        ExternalProject_Add(vendored_gnustep_back
            DEPENDS vendored_gnustep_gui
            DOWNLOAD_COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/gnustep-back" <SOURCE_DIR>
            BUILD_IN_SOURCE ON
            CONFIGURE_COMMAND ${gnustep_gui_environment} ./configure --prefix=${gnustep_prefix}
                --enable-server=x11 --enable-graphics=cairo --disable-glx ${gnustep_gui_flags}
            BUILD_COMMAND ${gnustep_gui_environment} ${LOGIC_GNU_MAKE} -j${gnustep_jobs} messages=no
            INSTALL_COMMAND ${gnustep_gui_environment} ${LOGIC_GNU_MAKE} install messages=no)
        add_library(logic_gnustep_gui_library SHARED IMPORTED GLOBAL)
        set_target_properties(logic_gnustep_gui_library PROPERTIES
            IMPORTED_LOCATION "${gnustep_gui}" IMPORTED_SONAME libgnustep-gui.so.0.33)
        add_dependencies(logic_gnustep_gui_library vendored_gnustep_gui vendored_gnustep_back)
    endif()

    ExternalProject_Add_Step(vendored_libobjc2 track_root_autorelease
        COMMAND ${CMAKE_COMMAND} -E true
        DEPENDEES configure
        DEPENDERS build
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/arc.mm"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/objc/objc-arc.h")
    add_library(logic_gnustep_objc SHARED IMPORTED GLOBAL)
    set_target_properties(logic_gnustep_objc PROPERTIES
        IMPORTED_LOCATION "${gnustep_objc}" IMPORTED_SONAME libobjc.so.4.6)
    target_include_directories(logic_gnustep_objc SYSTEM INTERFACE "${gnustep_prefix}/include")
    add_dependencies(logic_gnustep_objc vendored_libobjc2)
    ExternalProject_Add_Step(vendored_libobjc2 track_foreign_isa
        COMMAND ${CMAKE_COMMAND} -E true
        DEPENDEES configure
        DEPENDERS build
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/maccompat_foreign.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/maccompat_foreign.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/class.h"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/class_table.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/runtime.c"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/arc.mm"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/associate.m"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/objc_msgSend.x86-64.S"
            "${CMAKE_CURRENT_SOURCE_DIR}/libobjc2/CMakeLists.txt")

    add_library(logic_gnustep_base_library SHARED IMPORTED GLOBAL)
    set_target_properties(logic_gnustep_base_library PROPERTIES
        IMPORTED_LOCATION "${gnustep_base}" IMPORTED_SONAME libgnustep-base.so.1.32)
    add_dependencies(logic_gnustep_base_library vendored_gnustep_base)

    # Foundation is reached through the runtime, not by symbol, so the linker
    # must keep the library even though nothing references it.
    add_library(logic_gnustep_base INTERFACE)
    target_link_libraries(logic_gnustep_base INTERFACE logic_gnustep_objc
        "LINKER:--no-as-needed" logic_gnustep_base_library "LINKER:--as-needed")
    if(LOGIC_GNUSTEP_GUI)
        add_library(logic_gnustep_gui INTERFACE)
        target_link_libraries(logic_gnustep_gui INTERFACE logic_gnustep_base
            "LINKER:--no-as-needed" logic_gnustep_gui_library "LINKER:--as-needed")
    endif()
endif()
