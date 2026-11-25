# T7 compile/run check: builds the REAL main/ui sources (ui_core, theme, fonts, ui_frame, pages,
# splash) with the demo data layer (ui_demo.c, -DUI_DEMO_DATA) so the UI can be seen without T9.
# Options: -DT7_PLUGS=1..4  -DT7_SCENARIO=0..3  -DT7_SPEED=n   (see main/ui/ui_demo.c)
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS ../../../components)
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/../../../sdkconfig.defaults;${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(t7_ui)
