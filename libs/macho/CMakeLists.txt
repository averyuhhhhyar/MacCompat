add_library(logic_macho_host INTERFACE)
add_library(MacCompat::macho_host ALIAS logic_macho_host)
target_include_directories(logic_macho_host INTERFACE host/include)
target_link_libraries(logic_macho_host INTERFACE MacCompat::utils)

add_library(logic_macho
    intel_tlv.S intel_tlv_layout.cpp macho_tlv.cpp
    macho_compact_unwind.cpp macho_dependencies.cpp macho_dyld_info.cpp macho_exports.cpp
    macho_initializers.cpp macho_inspector.cpp macho_mapping.cpp macho_text_stub.cpp)
add_library(MacCompat::macho ALIAS logic_macho)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
find_package(Threads REQUIRED)
target_include_directories(logic_macho PUBLIC include)
target_link_libraries(logic_macho PUBLIC MacCompat::utils MacCompat::macho_host
    PRIVATE logic_warnings logic_options OpenSSL::Crypto Threads::Threads)

# pthread keys do not retain their callback's ELF image. Keep only the storage
# implementation resident in shared builds; guest mappings still retire normally.
if(BUILD_SHARED_LIBS)
    add_library(logic_macho_tlv_storage SHARED intel_tlv_storage.cpp)
    target_link_libraries(logic_macho_tlv_storage PRIVATE
        logic_warnings logic_options MacCompat::utils Threads::Threads)
    target_link_options(logic_macho_tlv_storage PRIVATE "LINKER:-z,nodelete")
    target_link_libraries(logic_macho PRIVATE logic_macho_tlv_storage)
else()
    target_sources(logic_macho PRIVATE intel_tlv_storage.cpp)
    target_link_options(logic_macho INTERFACE
        "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,SHARED_LIBRARY>:LINKER:-z,nodelete>"
        "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,MODULE_LIBRARY>:LINKER:-z,nodelete>")
endif()

if(BUILD_TESTING)
    add_executable(macho-inspector-unit-tests
        tests/intel_tlv_storage_test.cpp
        tests/macho_compact_unwind_test.cpp tests/macho_dependencies_test.cpp tests/macho_dyld_info_test.cpp
        tests/macho_inspector_test.cpp tests/macho_mapping_test.cpp)
    target_link_libraries(macho-inspector-unit-tests PRIVATE
        logic_warnings logic_options MacCompat::macho MacCompat::host GTest::gtest_main Threads::Threads)
    if(BUILD_SHARED_LIBS)
        # The linker can only wrap references linked into the test executable.
        target_sources(macho-inspector-unit-tests PRIVATE macho_mapping.cpp)
        target_link_libraries(macho-inspector-unit-tests PRIVATE logic_macho_tlv_storage)

        add_library(intel-tlv-test-module MODULE tests/intel_tlv_module.cpp)
        target_link_libraries(intel-tlv-test-module PRIVATE
            logic_warnings logic_options MacCompat::utils logic_macho_tlv_storage)
        # Check actual unloading of the client, independent of GNU-unique symbols.
        target_compile_options(intel-tlv-test-module PRIVATE "$<$<CXX_COMPILER_ID:GNU>:-fno-gnu-unique>")
        add_executable(intel-tlv-module-lifetime-test tests/intel_tlv_module_lifetime_test.cpp)
        target_link_libraries(intel-tlv-module-lifetime-test PRIVATE
            logic_warnings logic_options Threads::Threads ${CMAKE_DL_LIBS})
        add_dependencies(intel-tlv-module-lifetime-test intel-tlv-test-module)
        add_test(NAME macho-inspector.tlv-module-lifetime COMMAND intel-tlv-module-lifetime-test
            "$<TARGET_FILE:intel-tlv-test-module>" "$<TARGET_FILE:logic_macho_tlv_storage>")
        set_tests_properties(macho-inspector.tlv-module-lifetime PROPERTIES LABELS "fast;integration" TIMEOUT 15)
    endif()
    target_link_options(macho-inspector-unit-tests PRIVATE "LINKER:--wrap=mprotect")
    add_test(NAME macho-inspector.unit COMMAND macho-inspector-unit-tests)
    set_tests_properties(macho-inspector.unit PROPERTIES LABELS "fast;unit")
endif()
