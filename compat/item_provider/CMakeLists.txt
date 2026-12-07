include("${PROJECT_SOURCE_DIR}/cmake/GNUstepGlue.cmake")
add_gnustep_arc_library(logic_item_provider item_provider.m include/logic_compat/item_provider/data.h "")
add_library(MacCompat::item_provider ALIAS logic_item_provider)
