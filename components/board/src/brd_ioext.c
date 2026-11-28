/* Waveshare "IO_EXTENSION" chip at I2C 0x24 (not a plain CH422G).
 * Protocol (proven in esp32-s3-touch-poc): two-byte writes [reg, value].
 *   0x02 mode (1 = output), 0x03 output, 0x04 input, 0x05 PWM (backlight), 0x06 ADC (16-bit LE). */
#include "brd.h"
#include "brd_priv.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "brd_ioext";

#define BL_PCT_MIN 3  /* register is inverted: keep >= 3 % (register <= 247, Waveshare's clamp) */
#define BL_PCT_MAX 97 /* and <= 97 % (register >= 7): 100 % (register 0) flickers */

static i2c_master_dev_handle_t s_dev;
static SemaphoreHandle_t s_lock;
static uint8_t s_out;
static uint8_t s_bl_pct;

static esp_err_t wr(uint8_t reg, uint8_t val)
{
    const uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(s_dev, buf, sizeof buf, BRD_I2C_TIMEOUT_MS);
}

/* Diagnostics: raw register write, bypassing the cached output state. */
esp_err_t brd_ioext_write_raw(uint8_t reg, uint8_t val)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t e = wr(reg, val);
    xSemaphoreGive(s_lock);
    return e;
}

esp_err_t brd_ioext_init(void)
{
    if (s_dev) {
        return ESP_OK;
    }
    i2c_master_bus_handle_t bus = brd_i2c_bus();
    if (!bus) {
        return ESP_ERR_INVALID_STATE;
    }
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) {
        return ESP_ERR_NO_MEM;
    }
    const i2c_device_config_t dc = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = BRD_IOEXT_ADDR,
        .scl_speed_hz = 400000,
    };
    esp_err_t e = i2c_master_bus_add_device(bus, &dc, &s_dev);
    if (e != ESP_OK) {
        s_dev = NULL;
        return e;
    }
    /* All outputs. Safe initial levels: everything high (touch/LCD reset released, LCD VDD on;
     * IO4/IO5 were SD CS / CAN select in nav and stay high as there) except backlight enable. */
    s_out = (uint8_t)(0xFF & ~(1u << BRD_IO_BL_EN));
    e = wr(BRD_IOEXT_REG_MODE, 0xFF);
    if (e == ESP_OK) {
        e = wr(BRD_IOEXT_REG_OUT, s_out);
    }
    if (e == ESP_OK) {
        e = wr(BRD_IOEXT_REG_PWM, 0);
    }
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "no answer from 0x24: %s", esp_err_to_name(e));
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
    }
    return e;
}

esp_err_t brd_ioext_set(uint8_t pin, bool level)
{
    if (!s_dev || pin > 7) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    uint8_t v = s_out;
    if (level) {
        v |= (uint8_t)(1u << pin);
    } else {
        v &= (uint8_t)~(1u << pin);
    }
    esp_err_t e = wr(BRD_IOEXT_REG_OUT, v);
    if (e == ESP_OK) {
        s_out = v;
    }
    xSemaphoreGive(s_lock);
    return e;
}

esp_err_t brd_ioext_get(uint8_t pin, bool *level)
{
    if (!s_dev || pin > 7 || !level) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t reg = BRD_IOEXT_REG_IN;
    uint8_t v = 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t e = i2c_master_transmit_receive(s_dev, &reg, 1, &v, 1, BRD_I2C_TIMEOUT_MS);
    xSemaphoreGive(s_lock);
    if (e == ESP_OK) {
        *level = (v >> pin) & 1u;
    }
    return e;
}

esp_err_t brd_ioext_adc_read(uint16_t *raw)
{
    if (!s_dev || !raw) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t reg = BRD_IOEXT_REG_ADC;
    uint8_t b[2] = {0, 0};
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t e = i2c_master_transmit_receive(s_dev, &reg, 1, b, 2, BRD_I2C_TIMEOUT_MS);
    xSemaphoreGive(s_lock);
    if (e == ESP_OK) {
        *raw = (uint16_t)((b[1] << 8) | b[0]); /* low byte first, as in the reference */
    }
    return e;
}

esp_err_t brd_backlight_set(uint8_t percent)
{
    if (!s_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (percent > 100) {
        percent = 100;
    }
    esp_err_t e = ESP_OK;
    if (percent > 0) {
        /* The PWM register is INVERTED on this board (measured 2026-11-15):
         * 0 = full brightness, 128 = half, 255 = off. Waveshare clamps their
         * value at 97 "to prevent the screen from completely turning off",
         * so keep at least 3 % brightness (register <= 247). */
        /* Also avoid register 0 (100 %): the owner saw an even whole-screen
         * flicker in Day theme only. Waveshare never writes the extremes. */
        uint8_t p = percent < BL_PCT_MIN ? BL_PCT_MIN : percent;
        if (p > BL_PCT_MAX) {
            p = BL_PCT_MAX;
        }
        xSemaphoreTake(s_lock, portMAX_DELAY);
        e = wr(BRD_IOEXT_REG_PWM, (uint8_t)(((100u - p) * 255u) / 100u));
        xSemaphoreGive(s_lock);
        if (e == ESP_OK) {
            e = brd_ioext_set(BRD_IO_BL_EN, true);
        }
    } else {
        e = brd_ioext_set(BRD_IO_BL_EN, false);
    }
    if (e == ESP_OK) {
        s_bl_pct = percent;
    }
    return e;
}

uint8_t brd_backlight_get(void)
{
    return s_bl_pct;
}

void brd_ioext_bus_lock(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

void brd_ioext_bus_unlock(void)
{
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}
