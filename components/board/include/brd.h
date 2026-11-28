/*
 * brd: board support for the Waveshare ESP32-S3-Touch-LCD-7B.
 * 1024x600 RGB565 parallel panel, GT911 touch, IO-extension chip at 0x24.
 * Copied from esp32-nav-display and trimmed: no microSD, CAN or buzzer.
 * The RGB data/VSYNC pin map is a Kconfig choice (BRD_PINMAP, see README).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_lcd_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Pins -------------------------------------------------------------- */
#define BRD_PIN_I2C_SDA 8
#define BRD_PIN_I2C_SCL 9
#define BRD_PIN_TOUCH_INT 4

/* IO-extension pins (chip at I2C 0x24). */
#define BRD_IO_TOUCH_RST 1
#define BRD_IO_BL_EN 2
#define BRD_IO_LCD_RST 3
#define BRD_IO_LCD_VDD 6

#define BRD_LCD_W 1024
#define BRD_LCD_H 600

/** RGB565 from 8-bit components. */
#define BRD_RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xFF) >> 3)))

/* ---- Whole board ------------------------------------------------------- */
/**
 * Bring up I2C, IO extension, LCD (backlight on) and touch.
 * A touch or LCD failure does not abort the rest; the first such error is
 * returned. An I2C or IO-extension failure aborts (nothing works without it).
 */
esp_err_t brd_init(void);

/* ---- I2C (shared bus, SDA 8 / SCL 9) ----------------------------------- */
esp_err_t brd_i2c_init(void);
i2c_master_bus_handle_t brd_i2c_bus(void);

/* ---- IO extension (0x24); thread-safe ----------------------------------- */
esp_err_t brd_ioext_init(void);                    /* all outputs, safe levels, backlight off */
esp_err_t brd_ioext_set(uint8_t pin, bool level);  /* pin 0..7 */
esp_err_t brd_ioext_get(uint8_t pin, bool *level); /* reads the input register */
esp_err_t brd_ioext_adc_read(uint16_t *raw);       /* register 0x06, raw 16-bit (battery) */
/** Backlight 0..100 %. 0 switches IO2 off; >0 switches it on and sets PWM (clamped to 3..97 %). */
esp_err_t brd_backlight_set(uint8_t percent);
/** Diagnostics only: raw IO-extension register write (no cached state update). */
esp_err_t brd_ioext_write_raw(uint8_t reg, uint8_t val);
uint8_t brd_backlight_get(void);

/* ---- LCD ---------------------------------------------------------------- */
esp_err_t brd_lcd_init(void);
esp_lcd_panel_handle_t brd_lcd_panel(void);
/** Copy RGB565 pixels into the panel framebuffer; x1/y1 exclusive. */
esp_err_t brd_lcd_draw(int x0, int y0, int x1, int y1, const uint16_t *pixels);
/** Fill a rectangle with one RGB565 colour (clipped to the panel). */
esp_err_t brd_lcd_fill(int x, int y, int w, int h, uint16_t color);

/* ---- Touch (GT911) ------------------------------------------------------ */
esp_err_t brd_touch_init(void);
/** Polls the controller. Returns true and the first point while touched. */
bool brd_touch_get(uint16_t *x, uint16_t *y);
uint8_t brd_touch_i2c_addr(void); /* detected address (0x5D or 0x14), 0 if none */
/** Number of I2C bus recoveries done by brd_touch_get() since boot (0 = never needed). */
uint32_t brd_touch_recoveries(void);

/* ---- HW self test ------------------------------------------------------- */
/** Blocking, about 1 minute. Logs a PASS/FAIL line per step. Returns the number of failed steps. */
int brd_selftest_run(void);

#ifdef __cplusplus
}
#endif
