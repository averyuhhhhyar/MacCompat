foreach(source IN ITEMS
        incompatible_format_type.cpp
        invalid_format_specifier.cpp
        disabled_macro_invalid_format.cpp)
    set(format_backend_definition)
    if(LOGIC_USE_STD_FORMAT)
        list(APPEND format_backend_definition -DSPDLOG_USE_STD_FORMAT)
    endif()
    execute_process(
        COMMAND "${CXX_COMPILER}" -std=c++23 -fsyntax-only
            -DSPDLOG_ACTIVE_LEVEL=2
            ${format_backend_definition}
            "-I${SOURCE_DIR}/include"
            "-I${SOURCE_DIR}/third_party/spdlog/include"
            "${SOURCE_DIR}/tests/compile_fail/${source}"
        RESULT_VARIABLE result
        OUTPUT_VARIABLE output
        ERROR_VARIABLE error
    )

    if(result STREQUAL "0")
        message(FATAL_ERROR "${source}: invalid format compiled successfully")
    endif()
    if(NOT error MATCHES "[Ff]ormat|constant expression|consteval")
        message(FATAL_ERROR "${source}: compilation failed for an unexpected reason:\n${error}")
    endif()
endforeach()
