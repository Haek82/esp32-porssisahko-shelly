idf_component_register(
    SRCS "src/ps_port_idf.c"
    INCLUDE_DIRS "include"
    REQUIRES esp_timer freertos
)
