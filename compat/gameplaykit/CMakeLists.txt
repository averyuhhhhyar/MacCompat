include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")

add_gnustep_arc_library(logic_gameplaykit rtree.m include/logic_compat/gameplaykit/rtree.h "")
add_library(MacCompat::gameplaykit ALIAS logic_gameplaykit)
