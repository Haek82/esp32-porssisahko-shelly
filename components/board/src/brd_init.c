#include "brd.h"

#include "esp_log.h"

static const char *TAG = "brd";

esp_err_t brd_init(void)
{
    esp_err_t first = ESP_OK;
    esp_err_t e = brd_i2c_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "i2c init: %s", esp_err_to_name(e));
        return e;
    }
    e = brd_ioext_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "ioext init: %s", esp_err_to_name(e));
        return e;
    }
    e = brd_lcd_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "lcd init: %s", esp_err_to_name(e));
        first = e;
    }
    e = brd_touch_init();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "touch init: %s", esp_err_to_name(e));
        if (first == ESP_OK) {
            first = e;
        }
    }
    return first;
}
