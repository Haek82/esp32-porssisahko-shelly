/* GT911 touch on the shared I2C bus. Reset is on expander IO1, so the driver's own
 * reset handling is disabled (rst_gpio_num = NC) and the reset is done here.
 *
 * Self-healing: the GT911 / bus occasionally got stuck after init (every read failed, thousands of
 * "I2C read error" lines, no recovery; seen on the board in the first self-test run). brd_touch_get()
 * counts consecutive read errors; after RECOVER_AFTER_ERRORS of them (and at most every RECOVER_MIN_MS)
 * it resets the I2C bus, hard-resets the GT911 through IO1, re-probes 0x5D/0x14 and re-creates the
 * driver handle. One WARN line per recovery; the driver's own error logs are muted during a streak.
 * Back-off: recoveries that are not followed by a good read come ever further apart (2 s, 4 s, 8 s ...
 * up to RECOVER_MAX_MS), so a dead touch chip does not keep the bus busy; one good read resets it. */
#include "brd.h"
#include "brd_priv.h"

#include "driver/gpio.h"
#include "esp_lcd_io_i2c.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define RECOVER_AFTER_ERRORS 10
#define RECOVER_MIN_MS 2000
#define RECOVER_MAX_MS 60000
#define GT911_REG_STATUS 0x814E

static const char *TAG = "brd_touch";
static esp_lcd_touch_handle_t s_tp;
static esp_lcd_panel_io_handle_t s_io;
static uint8_t s_addr;
static uint32_t s_err_run;       /* consecutive read errors */
static uint32_t s_recoveries;
static int64_t s_last_recover_us = -((int64_t)RECOVER_MIN_MS * 1000);
static uint32_t s_gap_ms = RECOVER_MIN_MS;   /* time before the next recovery; doubles while they fail */
static bool s_muted;

/* The driver logs an E line per failed read (thousands per second in a stuck state): mute its tags
 * while a streak lasts, restore them (to ERROR, the default) when reads work again. */
static void drv_logs(bool mute)
{
    if (mute == s_muted) {
        return;
    }
    s_muted = mute;
    const esp_log_level_t l = mute ? ESP_LOG_NONE : ESP_LOG_ERROR;
    esp_log_level_set("GT911", l);
    esp_log_level_set("lcd_panel.io.i2c", l);
}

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

static void destroy_handle(void)
{
    if (s_tp) {
        esp_lcd_touch_del(s_tp);
        s_tp = NULL;
    }
    if (s_io) {
        esp_lcd_panel_io_del(s_io);
        s_io = NULL;
    }
}

static esp_err_t create_handle(void)
{
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_cfg.dev_addr = s_addr;
    io_cfg.scl_speed_hz = 400000;
    esp_err_t e = esp_lcd_new_panel_io_i2c(brd_i2c_bus(), &io_cfg, &s_io);
    if (e != ESP_OK) {
        s_io = NULL;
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
    e = esp_lcd_touch_new_i2c_gt911(s_io, &tp_cfg, &s_tp);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_touch_new_i2c_gt911: %s", esp_err_to_name(e));
        s_tp = NULL;
        esp_lcd_panel_io_del(s_io);
        s_io = NULL;
        return e;
    }
    /* Start from a clean status register (as the Arduino project does after every read). */
    const uint8_t zero = 0;
    esp_lcd_panel_io_tx_param(s_io, GT911_REG_STATUS, &zero, 1);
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
    e = create_handle();
    if (e != ESP_OK) {
        return e;
    }
    ESP_LOGI(TAG, "GT911 at 0x%02X", s_addr);
    return ESP_OK;
}

/* Bus reset (not while the IO expander is mid-transaction), GT911 hard reset, re-probe, new handle. */
static void recover(void)
{
    s_last_recover_us = esp_timer_get_time();
    s_recoveries++;
    const uint32_t gap = s_gap_ms;
    s_gap_ms = s_gap_ms >= RECOVER_MAX_MS / 2 ? RECOVER_MAX_MS : s_gap_ms * 2;   /* reset by a good read */
    const uint32_t errs = s_err_run;
    s_err_run = 0;
    drv_logs(true);

    brd_ioext_bus_lock();
    esp_err_t eb = i2c_master_bus_reset(brd_i2c_bus());
    brd_ioext_bus_unlock();

    destroy_handle();
    esp_err_t e = reset_and_detect();
    if (e == ESP_OK) {
        e = create_handle();
    }
    ESP_LOGW(TAG, "touch recovery #%u after %u read errors (back-off %u s): bus reset %s, GT911 %s (0x%02X)",
             (unsigned)s_recoveries, (unsigned)errs, (unsigned)(gap / 1000), eb == ESP_OK ? "ok" : esp_err_to_name(eb),
             e == ESP_OK ? "back" : esp_err_to_name(e), s_addr);
    if (e == ESP_OK) {
        drv_logs(false);
    }
}

bool brd_touch_get(uint16_t *x, uint16_t *y)
{
    if (!s_tp) {
        /* init failed or a recovery did not bring the chip back: retry at the normal rate */
        if (brd_i2c_bus() && esp_timer_get_time() - s_last_recover_us >= (int64_t)s_gap_ms * 1000) {
            recover();
        }
        return false;
    }
    if (esp_lcd_touch_read_data(s_tp) != ESP_OK) {
        if (++s_err_run >= 2) {
            drv_logs(true);
        }
        if (s_err_run >= RECOVER_AFTER_ERRORS &&
            esp_timer_get_time() - s_last_recover_us >= (int64_t)s_gap_ms * 1000) {
            recover();
        }
        return false;
    }
    if (s_err_run) {
        s_err_run = 0;
        drv_logs(false);
    }
    s_gap_ms = RECOVER_MIN_MS;   /* the chip answers: the next problem starts the back-off afresh */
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

uint32_t brd_touch_recoveries(void)
{
    return s_recoveries;
}
