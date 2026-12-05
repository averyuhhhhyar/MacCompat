add_library(logic_types INTERFACE)
add_library(MacCompat::types ALIAS logic_types)
target_include_directories(logic_types INTERFACE include)
