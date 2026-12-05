set(SPDLOG_INSTALL OFF CACHE BOOL "")
set(SPDLOG_BUILD_EXAMPLE OFF CACHE BOOL "")
set(SPDLOG_BUILD_TESTS OFF CACHE BOOL "")
set(SPDLOG_USE_STD_FORMAT "${LOGIC_USE_STD_FORMAT}" CACHE BOOL "" FORCE)
add_subdirectory(spdlog EXCLUDE_FROM_ALL SYSTEM)

if(BUILD_TESTING)
    set(BUILD_GMOCK OFF CACHE BOOL "")
    set(INSTALL_GTEST OFF CACHE BOOL "")
    add_subdirectory(googletest EXCLUDE_FROM_ALL SYSTEM)
endif()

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
