# The same two source lines and EMBED_TXTFILES as the real main/CMakeLists.txt must have.
# (Real main: "app_setup.c" in SRCS, "esp_http_server json settings shelly net" in REQUIRES, and
#  EMBED_TXTFILES "web/setup.html"; here the paths point into ../../../../main.)
set(MAIN_DIR ${CMAKE_CURRENT_LIST_DIR}/../../../../main)
idf_component_register(
    SRCS "main.c" "${MAIN_DIR}/app_setup.c"
    INCLUDE_DIRS "." "${MAIN_DIR}"
    REQUIRES common settings shelly net esp_http_server json esp_timer esp_system heap freertos log
    EMBED_TXTFILES "${MAIN_DIR}/web/setup.html"
)
