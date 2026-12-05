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
