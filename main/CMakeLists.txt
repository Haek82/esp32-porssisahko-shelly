# Bring-up version (T2); T9 takes this file over.
# UI sources: core, theme and the generated fonts; one file per page (ui/ui_page_*.c) is picked up
# by the glob below, so page tasks never edit this file. (No CONFIGURE_DEPENDS: ESP-IDF runs this
# file in script mode during its requirements scan. A new page needs a reconfigure.)
file(GLOB UI_FONT_SRCS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "ui/fonts/*.c")
file(GLOB UI_PAGE_SRCS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "ui/ui_page_*.c")

idf_component_register(
    SRCS "main.c" "ui/ui_core.c" "ui/ui_theme.c" ${UI_FONT_SRCS} ${UI_PAGE_SRCS}
    INCLUDE_DIRS "." "ui"
    REQUIRES common board lvgl__lvgl esp_lcd esp_system esp_psram heap esp_timer nvs_flash
             esp_wifi esp_netif esp_event esp_http_server
    # Page and app code reference weak/strong hooks across objects of this component.
    WHOLE_ARCHIVE
)
