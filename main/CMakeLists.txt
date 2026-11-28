# Firmware main component (T9). UI pages (ui/ui_page_*.c) and fonts are globbed so page tasks never
# edit this file. (No CONFIGURE_DEPENDS: ESP-IDF runs this file in script mode during its
# requirements scan. A new page needs a reconfigure.)
# ui/ui_demo.c is compiled but empty: its demo app_* implementation is only built with
# -DUI_DEMO_DATA (test/target/t7); here app.c / app_task.c implement app.h.
file(GLOB UI_FONT_SRCS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "ui/fonts/*.c")
file(GLOB UI_PAGE_SRCS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "ui/ui_page_*.c")

idf_component_register(
    SRCS "main.c" "app.c" "app_task.c" "app_setup.c"
         "ui/ui_core.c" "ui/ui_theme.c" "ui/ui_frame.c" "ui/ui_splash.c" "ui/ui_demo.c"
         ${UI_FONT_SRCS} ${UI_PAGE_SRCS}
    INCLUDE_DIRS "." "ui"
    EMBED_TXTFILES "web/setup.html"
    REQUIRES common board prices control shelly settings net
             lvgl__lvgl esp_lcd esp_system esp_psram heap esp_timer esp_app_format nvs_flash
             esp_wifi esp_netif esp_event esp_http_server json freertos log
    # Page and app code reference weak/strong hooks across objects of this component.
    WHOLE_ARCHIVE
)
