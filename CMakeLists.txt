cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Every cJSON parse in the build (setup page bodies, price and Shelly responses) stops at 32 levels
# of nesting instead of cJSON's default 1000: deep input must not recurse through a small task stack.
idf_build_set_property(COMPILE_DEFINITIONS "CJSON_NESTING_LIMIT=32" APPEND)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/version.txt")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/version.txt")
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/version.txt" PROJECT_VER LIMIT_COUNT 1)
endif()
project(porssi_panel)
