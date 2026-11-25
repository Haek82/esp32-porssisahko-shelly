idf_component_register(
    SRCS "src/brd_i2c.c" "src/brd_ioext.c" "src/brd_lcd.c" "src/brd_touch.c"
         "src/brd_init.c" "src/brd_selftest.c"
    INCLUDE_DIRS "include"
    PRIV_INCLUDE_DIRS "src"
    REQUIRES esp_lcd esp_driver_i2c esp_driver_gpio espressif__esp_lcd_touch espressif__esp_lcd_touch_gt911
    PRIV_REQUIRES freertos esp_timer heap log
)
