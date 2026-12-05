add_executable(macho-run main.cpp)
target_link_libraries(macho-run
    PRIVATE logic_warnings logic_options MacCompat::runtime MacCompat::bundle MacCompat::logging)
