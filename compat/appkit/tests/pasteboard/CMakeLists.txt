set(client "${CMAKE_CURRENT_BINARY_DIR}/client.o")
add_custom_command(OUTPUT "${client}"
    COMMAND ${LOGIC_OBJC_CLANG} ${gnustep_support_flags} ${gnustep_support_sanitizer}
        -MD -MF "${client}.d" -MQ "${client}" -c "${CMAKE_CURRENT_SOURCE_DIR}/client.m" -o "${client}"
    DEPENDS client.m vendored_gnustep_gui
    DEPFILE "${client}.d" VERBATIM)
add_executable(cold-pasteboard-test "${client}")
set_target_properties(cold-pasteboard-test PROPERTIES LINKER_LANGUAGE CXX)
target_link_libraries(cold-pasteboard-test PRIVATE logic_appkit_support logic_gnustep_gui logic_options)

add_test(NAME appkit.cold-pasteboard
    COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/run.sh" "$<TARGET_FILE:cold-pasteboard-test>")
set_tests_properties(appkit.cold-pasteboard PROPERTIES LABELS "integration"
    ENVIRONMENT "${gnustep_test_environment}" TIMEOUT 30 SKIP_RETURN_CODE 77)
