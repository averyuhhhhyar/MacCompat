add_library(logic_apple_archive file_stream.cpp)
add_library(MacCompat::apple_archive ALIAS logic_apple_archive)
target_include_directories(logic_apple_archive PUBLIC include)
target_link_libraries(logic_apple_archive PUBLIC MacCompat::macho_host
    PRIVATE logic_warnings logic_options MacCompat::darwin)
