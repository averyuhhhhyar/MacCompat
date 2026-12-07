include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
add_gnustep_arc_library(logic_itunes_library library.m include/logic_compat/itunes_library/library.h "")
add_library(MacCompat::itunes_library ALIAS logic_itunes_library)
