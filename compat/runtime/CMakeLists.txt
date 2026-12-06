add_library(logic_runtime gnustep_images.cpp launch.cpp)
add_library(MacCompat::runtime ALIAS logic_runtime)
target_include_directories(logic_runtime PUBLIC include)
target_link_libraries(logic_runtime
    PUBLIC MacCompat::macho
    PRIVATE logic_warnings logic_options MacCompat::application_services
        MacCompat::bundle MacCompat::cf_encoding
        MacCompat::coredata MacCompat::corefoundation MacCompat::darwin MacCompat::dispatch MacCompat::elf
        MacCompat::logging MacCompat::objc MacCompat::objc_host
        MacCompat::os_log MacCompat::security MacCompat::service_management MacCompat::swiftui)
if(LOGIC_GNUSTEP_GUI)
    target_compile_definitions(logic_runtime PRIVATE LOGIC_GNUSTEP_GUI)
    target_link_libraries(logic_runtime PRIVATE MacCompat::appkit logic_gnustep_gui)
endif()
