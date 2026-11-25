/* GT911 touch on the shared I2C bus. Reset is on expander IO1, so the driver's own
 * reset handling is disabled (rst_gpio_num = NC) and the reset is done here. */
#include "brd.h"

#include "driver/gpio.h"
#include "esp_lcd_io_i2c.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "brd_touch";
static esp_lcd_touch_handle_t s_tp;
static uint8_t s_addr;

/* The GT911 latches its I2C address from the INT level at the end of reset:
 * INT low -> 0x5D, INT high -> 0x14. Drive INT low for a deterministic 0x5D;
 * the probe below still accepts 0x14 in case the board strapping differs. */
static esp_err_t reset_and_detect(void)
{
    const gpio_config_t int_out = {
        .pin_bit_mask = 1ULL << BRD_PIN_TOUCH_INT,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&int_out);
    gpio_set_level(BRD_PIN_TOUCH_INT, 0);
    brd_ioext_set(BRD_IO_TOUCH_RST, false);
    vTaskDelay(pdMS_TO_TICKS(10));
    brd_ioext_set(BRD_IO_TOUCH_RST, true);
    vTaskDelay(pdMS_TO_TICKS(10));
    /* Release INT back to an input; the touch driver reconfigures it. */
    gpio_reset_pin(BRD_PIN_TOUCH_INT);
    gpio_set_direction(BRD_PIN_TOUCH_INT, GPIO_MODE_INPUT);
    vTaskDelay(pdMS_TO_TICKS(60));

    i2c_master_bus_handle_t bus = brd_i2c_bus();
    if (i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS, 50) == ESP_OK) {
        s_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS;
    } else if (i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP, 50) == ESP_OK) {
        s_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;
    } else {
        return ESP_ERR_NOT_FOUND;
    }
    return ESP_OK;
}

esp_err_t brd_touch_init(void)
{
    if (s_tp) {
        return ESP_OK;
    }
    if (!brd_i2c_bus()) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t e = reset_and_detect();
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "GT911 not found at 0x5D or 0x14");
        return e;
    }
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_cfg.dev_addr = s_addr;
    io_cfg.scl_speed_hz = 400000;
    e = esp_lcd_new_panel_io_i2c(brd_i2c_bus(), &io_cfg, &io);
    if (e != ESP_OK) {
        return e;
    }
    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = BRD_LCD_W,
        .y_max = BRD_LCD_H,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = BRD_PIN_TOUCH_INT,
        .levels = {.reset = 0, .interrupt = 0},
        .flags = {.swap_xy = 0, .mirror_x = 0, .mirror_y = 0},
    };
    e = esp_lcd_touch_new_i2c_gt911(io, &tp_cfg, &s_tp);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_touch_new_i2c_gt911: %s", esp_err_to_name(e));
        s_tp = NULL;
        return e;
    }
    ESP_LOGI(TAG, "GT911 at 0x%02X", s_addr);
    return ESP_OK;
}

bool brd_touch_get(uint16_t *x, uint16_t *y)
{
    if (!s_tp) {
        return false;
    }
    if (esp_lcd_touch_read_data(s_tp) != ESP_OK) {
        return false;
    }
    esp_lcd_touch_point_data_t pt[1];
    uint8_t n = 0;
    if (esp_lcd_touch_get_data(s_tp, pt, &n, 1) != ESP_OK || n == 0) {
        return false;
    }
    if (x) {
        *x = pt[0].x;
    }
    if (y) {
        *y = pt[0].y;
    }
    return true;
}

uint8_t brd_touch_i2c_addr(void)
{
    return s_tp ? s_addr : 0;
}
