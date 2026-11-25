set(MAIN_DIR ${CMAKE_CURRENT_LIST_DIR}/../../../../main)
file(GLOB UI_FONT_SRCS "${MAIN_DIR}/ui/fonts/*.c")
file(GLOB UI_PAGE_SRCS "${MAIN_DIR}/ui/ui_page_*.c")
idf_component_register(
    SRCS "main.c" "${MAIN_DIR}/ui/ui_core.c" "${MAIN_DIR}/ui/ui_theme.c" "${MAIN_DIR}/ui/ui_frame.c"
         "${MAIN_DIR}/ui/ui_splash.c" "${MAIN_DIR}/ui/ui_demo.c" ${UI_FONT_SRCS} ${UI_PAGE_SRCS}
    INCLUDE_DIRS "." "${MAIN_DIR}" "${MAIN_DIR}/ui"
    REQUIRES common board lvgl__lvgl esp_lcd esp_system esp_psram heap esp_timer nvs_flash
             prices control settings shelly net
)
if(NOT DEFINED T7_PLUGS)
    set(T7_PLUGS 1)
endif()
if(NOT DEFINED T7_SCENARIO)
    set(T7_SCENARIO 0)
endif()
if(NOT DEFINED T7_SPEED)
    set(T7_SPEED 1)
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE UI_DEMO_DATA UI_DEMO_PLUGS=${T7_PLUGS}
                           UI_DEMO_SCENARIO=${T7_SCENARIO} UI_DEMO_SPEED=${T7_SPEED})
