add_library(logic_swiftui STATIC unit_point.cpp)
add_library(MacCompat::swiftui ALIAS logic_swiftui)
target_include_directories(logic_swiftui PUBLIC include)
target_link_libraries(logic_swiftui PRIVATE logic_options logic_warnings)
