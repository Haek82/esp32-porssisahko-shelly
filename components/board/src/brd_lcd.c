/* RGB panel bring-up (Waveshare ESP32-S3-Touch-LCD-7B). The red data lines and VSYNC differ between
 * the two earlier projects: Kconfig choice BRD_PINMAP (NAV / PORSSISAHKO). Everything else is common. */
#include "brd.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "brd_lcd";
static esp_lcd_panel_handle_t s_panel;

#define FILL_STRIP_ROWS 8

#if CONFIG_BRD_PINMAP_PORSSISAHKO
#define PIN_VSYNC 6
#define PIN_R0 2
#define PIN_R1 3
#define PINMAP_NAME "PORSSISAHKO (R0..R4 = 2,3,42,41,40, VSYNC 6)"
#else
#define PIN_VSYNC 3
#define PIN_R0 1
#define PIN_R1 2
#define PINMAP_NAME "NAV (R0..R4 = 1,2,42,41,40, VSYNC 3)"
#endif

/* The RGB driver allocates its LCD and GDMA interrupts on the core that creates the panel, so the
 * panel is created by a short-lived task pinned to CONFIG_BRD_LCD_ISR_CORE. */
typedef struct {
    const esp_lcd_rgb_panel_config_t *cfg;
    esp_err_t    result;
    TaskHandle_t waiter;
} create_job_t;

static void create_task(void *arg)
{
    create_job_t *j = arg;
    j->result = esp_lcd_new_rgb_panel(j->cfg, &s_panel);
    xTaskNotifyGive(j->waiter);
    vTaskDelete(NULL);
}

static esp_err_t create_on_core(const esp_lcd_rgb_panel_config_t *cfg)
{
    create_job_t j = { .cfg = cfg, .result = ESP_FAIL, .waiter = xTaskGetCurrentTaskHandle() };
    if (xTaskCreatePinnedToCore(create_task, "lcd_new", 4096, &j, uxTaskPriorityGet(NULL), NULL,
                                CONFIG_BRD_LCD_ISR_CORE) != pdPASS) {
        return esp_lcd_new_rgb_panel(cfg, &s_panel);   /* fallback: interrupts on this core */
    }
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    return j.result;
}

esp_err_t brd_lcd_init(void)
{
    if (s_panel) {
        return ESP_OK;
    }
    /* Reset sequence through the expander, then backlight, then 100 ms before
     * the RGB clock starts (proven in both earlier projects). */
    esp_err_t e = brd_ioext_set(BRD_IO_LCD_RST, false);
    if (e != ESP_OK) {
        return e;
    }
    vTaskDelay(pdMS_TO_TICKS(20));
    brd_ioext_set(BRD_IO_LCD_RST, true);
    vTaskDelay(pdMS_TO_TICKS(20));
    brd_backlight_set(100);
    vTaskDelay(pdMS_TO_TICKS(100));

    esp_lcd_rgb_panel_config_t cfg = {
        .clk_src = LCD_CLK_SRC_DEFAULT,
        .timings = {
            .pclk_hz = CONFIG_BRD_LCD_PCLK_MHZ * 1000 * 1000,
            .h_res = BRD_LCD_W,
            .v_res = BRD_LCD_H,
#if CONFIG_BRD_LCD_TIMING_PORSSISAHKO
            /* esp32-porssisahko: active-high syncs, rising PCLK edge. */
            .hsync_pulse_width = 48,
            .hsync_back_porch = 128,
            .hsync_front_porch = 40,
            .vsync_pulse_width = 3,
            .vsync_back_porch = 45,
            .vsync_front_porch = 13,
            .flags = {
                .hsync_idle_low = 1,
                .vsync_idle_low = 1,
                .pclk_active_neg = 0,
            },
#else
            /* Waveshare vendor set (esp32-s3-touch-poc). */
            .hsync_pulse_width = 162,
            .hsync_back_porch = 152,
            .hsync_front_porch = 48,
            .vsync_pulse_width = 45,
            .vsync_back_porch = 13,
            .vsync_front_porch = 3,
            .flags = {
                .pclk_active_neg = 1,
            },
#endif
        },
        .data_width = 16,
        .bits_per_pixel = 16,
        .num_fbs = 2,
        .bounce_buffer_size_px = BRD_LCD_W * CONFIG_BRD_LCD_BOUNCE_ROWS,
        .hsync_gpio_num = 46,
        .vsync_gpio_num = PIN_VSYNC,
        .de_gpio_num = 5,
        .pclk_gpio_num = 7,
        .disp_gpio_num = -1,
        .data_gpio_nums = {
            /* B0..B4 */ 14, 38, 18, 17, 10,
            /* G0..G5 */ 39, 0, 45, 48, 47, 21,
            /* R0..R4 */ PIN_R0, PIN_R1, 42, 41, 40,
        },
        .flags = {
            .fb_in_psram = 1,
        },
    };

    e = create_on_core(&cfg);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_rgb_panel: %s (PSRAM in OPI mode?)", esp_err_to_name(e));
        s_panel = NULL;
        return e;
    }
    e = esp_lcd_panel_init(s_panel);
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_panel_init: %s", esp_err_to_name(e));
        esp_lcd_panel_del(s_panel);
        s_panel = NULL;
        return e;
    }
    brd_lcd_fill(0, 0, BRD_LCD_W, BRD_LCD_H, 0);
    ESP_LOGI(TAG, "RGB panel up: %dx%d, pclk %d MHz, bounce %d rows, ISRs on core %d, timing %s, pin map %s", BRD_LCD_W,
             BRD_LCD_H, CONFIG_BRD_LCD_PCLK_MHZ, CONFIG_BRD_LCD_BOUNCE_ROWS, CONFIG_BRD_LCD_ISR_CORE,
#if CONFIG_BRD_LCD_TIMING_PORSSISAHKO
             "porssisahko",
#else
             "vendor",
#endif
             PINMAP_NAME);
    return ESP_OK;
}

esp_lcd_panel_handle_t brd_lcd_panel(void)
{
    return s_panel;
}

esp_err_t brd_lcd_draw(int x0, int y0, int x1, int y1, const uint16_t *pixels)
{
    if (!s_panel) {
        return ESP_ERR_INVALID_STATE;
    }
    return esp_lcd_panel_draw_bitmap(s_panel, x0, y0, x1, y1, pixels);
}

esp_err_t brd_lcd_fill(int x, int y, int w, int h, uint16_t color)
{
    if (!s_panel) {
        return ESP_ERR_INVALID_STATE;
    }
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > BRD_LCD_W) {
        w = BRD_LCD_W - x;
    }
    if (y + h > BRD_LCD_H) {
        h = BRD_LCD_H - y;
    }
    if (w <= 0 || h <= 0) {
        return ESP_OK;
    }
    uint16_t *buf = heap_caps_malloc((size_t)w * FILL_STRIP_ROWS * sizeof(uint16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) {
        return ESP_ERR_NO_MEM;
    }
    for (int i = 0; i < w * FILL_STRIP_ROWS; i++) {
        buf[i] = color;
    }
    esp_err_t e = ESP_OK;
    for (int row = 0; row < h && e == ESP_OK; row += FILL_STRIP_ROWS) {
        int n = (h - row) < FILL_STRIP_ROWS ? (h - row) : FILL_STRIP_ROWS;
        e = esp_lcd_panel_draw_bitmap(s_panel, x, y + row, x + w, y + row + n, buf);
    }
    heap_caps_free(buf);
    return e;
}
