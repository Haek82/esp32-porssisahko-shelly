#include "brd.h"

#include "esp_log.h"

static const char *TAG = "brd_i2c";
static i2c_master_bus_handle_t s_bus;

esp_err_t brd_i2c_init(void)
{
    if (s_bus) {
        return ESP_OK;
    }
    const i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = BRD_PIN_I2C_SDA,
        .scl_io_num = BRD_PIN_I2C_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true, /* board has external pull-ups; harmless */
    };
    esp_err_t e = i2c_new_master_bus(&cfg, &s_bus);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "i2c_new_master_bus: %s", esp_err_to_name(e));
        s_bus = NULL;
    }
    return e;
}

i2c_master_bus_handle_t brd_i2c_bus(void)
{
    return s_bus;
}
