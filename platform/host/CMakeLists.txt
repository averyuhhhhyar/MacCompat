add_library(logic_host INTERFACE)
add_library(MacCompat::host ALIAS logic_host)
target_include_directories(logic_host INTERFACE include)
