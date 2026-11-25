idf_component_register(
    SRCS "src/sh_parse.c" "src/sh_cloud.c"
    INCLUDE_DIRS "include"
    REQUIRES common json net esp_timer freertos heap
)
