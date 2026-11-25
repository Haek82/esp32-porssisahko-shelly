# set.c and set_ram.c are pure C (host-tested); set_nvs.c needs ESP-IDF (nvs_flash).
idf_component_register(
    SRCS "src/set.c" "src/set_ram.c" "src/set_nvs.c"
    INCLUDE_DIRS "include"
    REQUIRES common control shelly nvs_flash
)
